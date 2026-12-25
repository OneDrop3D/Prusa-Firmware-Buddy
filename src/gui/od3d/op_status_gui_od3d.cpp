/// @file
#include "op_status_gui_od3d.hpp"
#include "atelier_od3d.hpp"

#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>
#include <client_response_texts.hpp>
#include <common/fsm_base_types.hpp>
#include <common/marlin_vars.hpp>
#include <common/error_code_mangle.hpp>
#include <error_codes.hpp>
#include <find_error.hpp>
#include <feature/od3d/load_cancel_od3d.hpp>
#include <feature/od3d/pause_reason_od3d.hpp>
#include <feature/print_status_message/print_status_message_formatter_buddy.hpp>
#include <feature/print_status_message/print_status_message_mgr.hpp>
#include <fsm_loadunload_type.hpp>
#include <i18n.h>
#include <marlin_client.hpp>
#include <option/has_anfc.h>
#include <option/has_auto_retract.h>
#include <option/has_extruder_fsensor.h>
#include <option/has_indx.h>
#include <option/has_loadcell.h>
#include <option/has_mmu2.h>
#include <option/has_nozzle_cleaner.h>
#include <option/has_side_fsensor.h>
#include <sound.hpp>
#include <timing.h>
#include <utils/timing/rate_limiter.hpp>
#include <utils/string_builder.hpp>
#if HAS_MMU2()
    #include <feature/od3d/filament_memory_od3d.hpp>
    #include <feature/od3d/spool_remap_od3d.hpp>
    #include <mmu2/mmu2_error_converter.h>
#endif

#if HAS_LOADCELL() && HAS_MMU2()
    #include <feature/od3d/pa_od3d.hpp>
#endif

namespace od3d::op_status {

namespace {

    using Phase = PhasesLoadUnload;
    using atelier::Op;
    namespace lc = load_cancel;

    Tracker tracker;
    RateLimiter<uint32_t> limiter { 50 };
    CancelPress press; ///< « Stop » de Prusa envoyé par cancel() ou une réponse à une question, appui refusé (UI-01)
    bool stop_on_error = false; ///< « Stop » répondu à une erreur : l'opération s'arrête depuis l'erreur
    std::optional<uint16_t> sounded; ///< dernière phase vue, son bip joué (rien : pas d'opération)
    bool sounding = false; ///< cette phase a sonné : son son s'arrête avec elle
    pause_reason::Reason pause = pause_reason::Reason::none; ///< relue avec la machine : le texte et son numéro vont ensemble
    uint8_t pause_count = 0;
    const char *error_text = nullptr; ///< ce que Prusa dit de la dernière erreur : ce qui est arrivé, quoi faire

    constexpr const char *dot = " \xC2\xB7 ";

    bool waiting_temp(Phase phase) {
        return phase == Phase::WaitingTemp_stoppable || phase == Phase::WaitingTemp_unstoppable;
    }

    /// « Stop » de Prusa dans cette phase (une erreur du MMU a ses propres boutons)
    bool takes_stop(Phase phase) {
#if HAS_MMU2()
        if (phase == Phase::MMU_ERRWaitingForUser) {
            return false;
        }
#endif
        const PhaseResponses &available = ClientResponses::get_available_responses(FSMAndPhase(phase));
        return std::ranges::find(available, Response::Stop) != available.end();
    }

    /// Ce que fait « Arrêter » dans cette phase, pour cette action (même règle que ScreenLoadUnload pour la nôtre)
    CancelBy cancel_by_of(Phase phase, Need need, bool can_stop, Action action) {
        // MMU muet : rien ne finit seul, « Arrêter » vaut à toute étape et pour toute opération (audit du 22/12, n° 24)
        const bool mmu_silent = lc::instance.can_give_up() && !atelier::mmu_active();
        // F43 : pendant la purge, « Stop » ne finit que la purge (INDX : Purging_unstoppable, sans « Stop »)
        return cancel_by(need, can_stop, phase == Phase::Purging_stoppable, own_cancel_allowed(need, can_stop, lc::instance.available() || mmu_silent, action == Action::unload && !mmu_silent, waiting_temp(phase)));
    }

    /// La demande de nos écrans si elle existe, sinon le mode de Prusa (absent : début d'une commande du MMU, erreur du MMU)
    Action action_of(std::optional<atelier::Request> request, std::optional<LoadUnloadMode> mode, bool printing) {
        if (request) {
            static constexpr Action of_op[] = { Action::load, Action::unload, Action::preload, Action::preload_all, Action::eject, Action::cut };
            static_assert(std::size(of_op) == size_t(std::to_underlying(Op::cut)) + 1);
            return of_op[std::to_underlying(request->op)];
        }
        if (!mode) {
            return Action::none;
        }
        switch (*mode) {
        case LoadUnloadMode::Change:
            return Action::change;
        case LoadUnloadMode::Load:
            // Un T du G-code : le MMU publie son mode Load, sans demande de l'atelier (il ne lance rien pendant une impression)
            return HAS_MMU2() && printing && atelier::mmu_active() ? Action::tool_change : Action::load;
        case LoadUnloadMode::Unload:
            return Action::unload;
        case LoadUnloadMode::Purge:
            return Action::purge;
        case LoadUnloadMode::FilamentStuck:
            return Action::reload;
        case LoadUnloadMode::Test:
            return Action::test;
        case LoadUnloadMode::Cut:
            return Action::cut;
        case LoadUnloadMode::Eject:
            return Action::eject;
        }
        return Action::none; // mode inconnu
    }

    /// Les sons de ScreenFilamentChange : un bip quand Prusa attend l'utilisateur ; M600 et fin de bobine l'appellent.
    /// Rend vrai si la phase a sonné
    bool play_phase_sound(Phase phase, Action action) {
        if (!calls_user(std::to_underlying(phase))) {
            return false;
        }
        sound::play(SoundType::single_beep);
        if (phase == Phase::IsFilamentUnloaded && (action == Action::change || action == Action::reload)) {
            sound::play(SoundType::waiting_beep);
        }
        return true;
    }

} // namespace

Need need_of(PhasesLoadUnload phase) {
    switch (phase) {
#if HAS_MMU2()
    case Phase::MMU_ERRWaitingForUser:
#endif
#if HAS_LOADCELL() && HAS_EXTRUDER_FSENSOR()
    case Phase::FilamentStuck:
#endif
#if HAS_SIDE_FSENSOR() && HAS_EXTRUDER_FSENSOR()
    case Phase::LoadingObstruction_stoppable:
    case Phase::LoadingObstruction_unstoppable:
#endif
#if HAS_INDX()
    case Phase::FilamentCalibrationFailed:
#endif
        return Need::fix;
    default:
        break; // OPT_UncommitedUsage (NFC) : un avertissement, sa réponse « Ignorer » en fait une question (T105)
    }
    const PhaseResponses &available = ClientResponses::get_available_responses(FSMAndPhase(phase));
    return std::ranges::any_of(available, [](Response r) { return r != Response::_none && r != Response::Stop; }) ? Need::answer : Need::none;
}

bool calls_user(uint16_t phase) {
    switch (Phase(phase)) {
    case Phase::IsFilamentUnloaded:
    case Phase::FilamentNotInFS:
    case Phase::UserPush_stoppable:
    case Phase::UserPush_unstoppable:
    case Phase::MakeSureInserted_stoppable:
    case Phase::MakeSureInserted_unstoppable:
    case Phase::AwaitingFilament_stoppable:
    case Phase::AwaitingFilament_unstoppable:
    case Phase::IsColor:
    case Phase::IsColorPurge:
#if HAS_INDX()
    case Phase::FilamentCalibrationFailed:
#endif
        return true;
    default:
        return false;
    }
}

const char *response_text(Response response, uint16_t phase) {
    switch (Phase(phase)) {
    case Phase::IsFilamentUnloaded:
        return response == Response::Yes ? N_("It is out") : N_("It is stuck");
    case Phase::IsFilamentInGear:
        return response == Response::Yes ? N_("It is held") : N_("It slides");
    case Phase::IsColor:
    case Phase::IsColorPurge:
        return response == Response::Yes ? N_("Yes, continue") : response == Response::Purge_more ? N_("Purge again")
                                                                                                  : N_("Load again");
#if HAS_LOADCELL() && HAS_EXTRUDER_FSENSOR()
    case Phase::FilamentStuck:
        if (response == Response::Disable) {
            return N_("Turn off the detection");
        }
        break;
#endif
    default:
        break;
    }
    switch (response) {
    case Response::Yes:
        return N_("Yes");
    case Response::No:
        return N_("No");
    case Response::Retry:
        return N_("Retry");
    case Response::Continue:
        return N_("Continue");
    case Response::Unload:
        return N_("Unload");
    case Response::Purge_more:
        return N_("Purge more");
    case Response::Restart:
        return N_("Restart the MMU"); // seule une erreur du MMU le propose
    case Response::Slowly:
        return N_("Slowly");
    case Response::MMU_disable:
        return N_("Disable MMU");
    case Response::Disable:
        return N_("Disable");
    case Response::Ignore:
        return N_("Ignore");
    case Response::Help:
        return N_("Help");
    default:
        return get_response_text(response);
    }
}

const char *instruction_text(uint16_t phase) {
    switch (Phase(phase)) {
    case Phase::IsFilamentUnloaded:
        return N_("Pull gently on the filament: is it out of the extruder?");
    case Phase::FilamentNotInFS:
        return N_("Remove all the filament from the extruder.");
    case Phase::ManualUnload_continuable:
    case Phase::ManualUnload_uncontinuable:
        return N_("Open the extruder lever and pull the filament out by hand.");
    case Phase::UserPush_stoppable:
    case Phase::UserPush_unstoppable:
        return N_("Push the filament into the extruder and, while still pushing, touch Continue.");
    case Phase::MakeSureInserted_stoppable:
    case Phase::MakeSureInserted_unstoppable:
    case Phase::AwaitingFilament_stoppable:
    case Phase::AwaitingFilament_unstoppable:
        return N_("Make sure the filament is inserted through the sensor.");
    case Phase::IsFilamentInGear:
        return N_("Pull gently on the filament: does the extruder hold it?");
    case Phase::IsColor:
    case Phase::IsColorPurge:
        return N_("The nozzle has just pushed out filament.\nIs it only the new color?");
#if HAS_ANFC()
    case Phase::OPT_UncommitedUsage:
        return N_("There is filament usage to be written to the OpenPrintTag. Make sure the spool is close to the NFC reader.");
#endif
#if HAS_INDX()
    case Phase::FilamentCalibrationFailed:
        return N_("Make sure the filament is properly inserted.");
#endif
#if HAS_MMU2()
    case Phase::LoadFilamentIntoMMU:
        return N_("Touch Continue, then push the filament into the MMU.");
#endif
    default:
        return step_text(phase);
    }
}

const char *step_text(uint16_t phase) {
    // 22/12 : des mots courants (« Avance dans le MMU », pas « Vers la FINDA ») ; UI-03 : des noms courts, pour que « action · étape » tienne sur la ligne du bandeau ; la consigne entière est dans
    // instruction_text (la feuille de la question)
    switch (Phase(phase)) {
    case Phase::initial:
        return N_("Getting ready");
    case Phase::ChangingTool:
        return N_("Changing tool");
    case Phase::Parking_stoppable:
    case Phase::Parking_unstoppable:
        return N_("Moving aside");
    case Phase::WaitingTemp_stoppable:
    case Phase::WaitingTemp_unstoppable:
        return N_("Reaching temperature");
    case Phase::Ramming_stoppable:
    case Phase::Ramming_unstoppable:
        return N_("Shaping the tip");
    case Phase::Unloading_stoppable:
    case Phase::Unloading_unstoppable:
        return N_("Unloading");
    case Phase::IsFilamentUnloaded:
        return N_("Filament unloaded?");
    case Phase::FilamentNotInFS:
        return N_("Clear the sensor");
    case Phase::ManualUnload_continuable:
    case Phase::ManualUnload_uncontinuable:
        return N_("Unload by hand");
    case Phase::UserPush_stoppable:
    case Phase::UserPush_unstoppable:
        return N_("Push the filament");
    case Phase::MakeSureInserted_stoppable:
    case Phase::MakeSureInserted_unstoppable:
    case Phase::AwaitingFilament_stoppable:
    case Phase::AwaitingFilament_unstoppable:
        return N_("Insert the filament");
    case Phase::Inserting_stoppable:
    case Phase::Inserting_unstoppable:
    case Phase::LoadingToGears_stoppable:
    case Phase::LoadingToGears_unstoppable:
        return N_("Inserting");
    case Phase::IsFilamentInGear:
        return N_("Filament in gear?");
    case Phase::Ejecting_stoppable:
    case Phase::Ejecting_unstoppable:
        return N_("Ejecting");
    case Phase::Loading_stoppable:
    case Phase::Loading_unstoppable:
        return N_("To the nozzle");
    case Phase::Purging_stoppable:
    case Phase::Purging_unstoppable:
        return N_("Purging");
    case Phase::IsColor:
    case Phase::IsColorPurge:
        return N_("Color correct?");
    case Phase::Unparking:
        return N_("Unparking");
#if HAS_NOZZLE_CLEANER()
    case Phase::UnloadNozzleCleaning:
    case Phase::LoadNozzleCleaning:
        return N_("Cleaning nozzle");
#endif
#if HAS_AUTO_RETRACT()
    case Phase::AutoRetracting:
        return N_("Auto-retracting filament");
#endif
#if HAS_ANFC()
    case Phase::OPT_UncommitedUsage:
        return N_("Spool near NFC reader");
#endif
#if HAS_INDX()
    case Phase::FilamentCalibrationFailed:
        return N_("Insert the filament");
#endif
#if HAS_MMU2()
    case Phase::LoadFilamentIntoMMU:
        return N_("Push into the MMU");
    case Phase::MMU_EngagingIdler:
    case Phase::MMU_ERREngagingIdler:
        return N_("Gripping the filament");
    case Phase::MMU_DisengagingIdler:
    case Phase::MMU_ERRDisengagingIdler:
        return N_("Filament released");
    case Phase::MMU_UnloadingToFinda:
        return N_("Back to the MMU");
    case Phase::MMU_UnloadingToPulley:
        return N_("Back inside the MMU");
    case Phase::MMU_FeedingToFinda:
        return N_("Into the MMU");
    case Phase::MMU_FeedingToBondtech:
        return N_("Up to the extruder");
    case Phase::MMU_FeedingToNozzle:
        return N_("To the nozzle");
    case Phase::MMU_AvoidingGrind:
        return N_("Sparing the filament");
    case Phase::MMU_FinishingMoves:
        return N_("Finishing moves");
    case Phase::MMU_ERRInternal:
        return N_("MMU error");
    case Phase::MMU_ERRHelpingFilament:
        return N_("Helping the filament");
    case Phase::MMU_ERRTMCFailed:
        return N_("Motor error");
    case Phase::MMU_UnloadingFilament:
        return N_("Unloading filament");
    case Phase::MMU_LoadingFilament:
        return N_("Loading filament");
    case Phase::MMU_SelectingFilamentSlot:
        return N_("Selecting filament slot");
    case Phase::MMU_PreparingBlade:
        return N_("Preparing blade");
    case Phase::MMU_PushingFilament:
        return N_("Pushing filament");
    case Phase::MMU_PerformingCut:
        return N_("Performing cut");
    case Phase::MMU_ReturningSelector:
        return N_("Selector back");
    case Phase::MMU_ParkingSelector:
        return N_("Selector to rest");
    case Phase::MMU_EjectingFilament:
        return N_("Ejecting filament");
    case Phase::MMU_RetractingFromFinda:
        return N_("Back inside the MMU");
    case Phase::MMU_Homing:
        return N_("Homing");
    case Phase::MMU_MovingSelector:
        return N_("Moving selector");
    case Phase::MMU_FeedingToFSensor:
        return N_("To the sensor");
    case Phase::MMU_HWTestBegin:
        return N_("HW test begin");
    case Phase::MMU_HWTestIdler:
        return N_("HW test idler");
    case Phase::MMU_HWTestSelector:
        return N_("HW test selector");
    case Phase::MMU_HWTestPulley:
        return N_("HW test pulley");
    case Phase::MMU_HWTestCleanup:
        return N_("HW test cleanup");
    case Phase::MMU_HWTestExec:
        return N_("HW test exec");
    case Phase::MMU_HWTestDisplay:
        return N_("HW test display");
    case Phase::MMU_ErrHwTestFailed:
        return N_("MMU test failed");
#endif
    default:
        return nullptr; // début d'une opération du MMU, ou erreur (son titre est sur son écran)
    }
}

void action_text(std::span<char> out, Action action, uint8_t slot) {
    // Avec un emplacement : un mot et le numéro (le bandeau est étroit ; INDX : le numéro de la tête) ; sans : les noms
    // de ScreenFilamentChange
    const char *with_slot = nullptr;
    const char *alone = N_("Filament");
    switch (action) {
    case Action::none:
        break;
    case Action::load:
        with_slot = N_("Loading %d");
        alone = N_("Loading");
        break;
    case Action::unload:
        with_slot = N_("Unloading %d");
        alone = N_("Unloading");
        break;
    case Action::change:
        alone = N_("Changing filament");
        break;
    case Action::purge:
        alone = N_("Purging filament");
        break;
    case Action::test:
        alone = N_("Testing filament");
        break;
    case Action::reload:
        alone = N_("Reloading");
        break;
    case Action::preload:
        with_slot = N_("Preloading %d");
        alone = N_("Preloading the MMU");
        break;
    case Action::preload_all:
        with_slot = N_("Preloading %d"); // MMU-6 : l'emplacement en cours de la série
        alone = N_("Preloading the MMU");
        break;
    case Action::eject:
        with_slot = N_("Ejecting %d");
        alone = N_("Ejecting filament");
        break;
    case Action::cut:
        with_slot = N_("Cutting %d");
        alone = N_("Cutting");
        break;
    case Action::tool_change:
        alone = N_("Changing spool"); // shortcut: la bobine visée n'est pas publiée par Prusa, sans numéro tant qu'elle ne l'est pas
        break;
    }
    if (with_slot && slot != no_slot) {
        StringViewUtf8Parameters<4> params;
        _(with_slot).formatted(params, slot + 1).copyToRAM(out);
    } else {
        _(alone).copyToRAM(out);
    }
}

const char *text() {
    static std::array<char, 128> out; // un seul bandeau à la fois ; ui::Status le montre par son adresse
    out[0] = '\0';
    const Sample &s = tracker.now();
    const Failure &f = tracker.failure();
    StringBuilder sb(out);
    std::array<char, 32> action;
    uint16_t step = 0;
    if (shows_pause()) {
        if (pause != pause_reason::Reason::mmu_silent) { // l'impression attend le MMU : elle n'est pas en pause
            sb.append_string_view(_("Pause"));
            sb.append_string(dot);
        }
        // Un fichier qui se met en pause dit souvent pourquoi lui-même (M117 avant M601)
        if (const auto msg = print_status_message().current_message(); msg && pause == pause_reason::Reason::file) {
            PrintStatusMessageFormatterBuddy::format(sb, msg.message);
        } else {
            sb.append_string_view(_(pause_reason::text(pause)));
        }
        return out.data();
    }
    if (s.active && s.need != Need::fix) {
        // L'action toujours, puis l'étape, ou ce que devient l'appui sur « Arrêter » (UI-01)
        action_text(action, s.action, s.slot);
        sb.append_string(action.data());
        if (s.cancelling || s.refused || s.ending_purge) {
            sb.append_string(dot);
            sb.append_string_view(_(s.cancelling ? N_("Stopping...") : s.refused ? N_("Can't stop this step")
                                                                                 : N_("Ending purge...")));
            return out.data();
        }
        step = s.phase;
    } else if (f.shown()) {
        // Une erreur en cours (elle vient d'être retenue) ou la dernière action échouée : l'étape d'avant l'erreur
        if (f.action == Action::none) { // erreur sans opération connue : l'étape seule, pas « Filament failed »
            if (const char *t = step_text(f.step)) {
                sb.append_string_view(_(t));
                return out.data();
            }
        }
        action_text(action, f.action, f.slot);
        StringViewUtf8Parameters<32> params;
        sb.append_string_view(_("%s failed").formatted(params, action.data()));
        step = f.step;
    } else {
        return out.data();
    }
    if (const char *t = step_text(step)) {
        sb.append_string(dot);
        sb.append_string_view(_(t));
    }
    return out.data();
}

void gui_step() {
#if HAS_LOADCELL() && HAS_MMU2()
    pa::gui_step(); // le message de la mesure automatique du PA, traduit ici plutôt que dans le fil de Marlin
#endif
#if HAS_MMU2()
    using spool_remap::Refusal;
    if (const Refusal why = spool_remap::take_refusal(); why != Refusal::none) {
        show_notice(why == Refusal::measuring ? _("PA measurement\nin progress")
                : why == Refusal::busy        ? _("Printer busy.\nTry again.")
                : why == Refusal::too_late    ? _("Spool already\nbeing loaded")
                                              : _("Other material:\nnot possible"));
    }
#endif
    const uint32_t now_ms = ticks_ms();
    if (!limiter.check(now_ms)) {
        return;
    }
    if (const auto r = pause_reason::shown(); r != pause) {
        pause = r;
        ++pause_count;
    }
    const auto state = marlin_vars().peek_fsm_states([](const fsm::States &s) { return s[ClientFSM::Load_unload]; });
    Sample s;
    if (!state) {
        stop_on_error = false;
        press.step(false, 0, now_ms);
        tracker.feed(s, now_ms);
        sounded.reset();
        if (std::exchange(sounding, false)) {
            sound::stop(); // fin de l'opération : comme la fermeture de ScreenFilamentChange
        }
        return;
    }

    const Phase phase = GetEnumFromPhaseIndex<Phase>(state->GetPhase());
    s.active = true;
    s.phase = std::to_underlying(phase);
    s.need = need_of(phase);
    s.can_stop = takes_stop(phase);
    const bool lost = press.step(true, s.phase, now_ms);
    s.cancelling = lc::instance.cancelling() || press.cancelling();
    s.refused = press.refused();
    s.ending_purge = press.ending_purge();
    s.stopped = stop_on_error;

    std::optional<LoadUnloadMode> mode;
    switch (phase) {
#if HAS_MMU2()
    case Phase::MMU_ERRWaitingForUser:
        // Un pointeur vers l'erreur, pas FSMLoadUnloadData (comme island::take) ; ses boutons ne sont pas ceux de la phase
        {
            const auto *desc = fsm::deserialize_data<const MMU2::MMUErrDesc *>(state->GetData());
            s.error = std::to_underlying(desc->err_code);
            error_text = desc->err_text;
        }
        break;
    case Phase::MMUDummyStartNoAttention:
        break; // données vides (mode lu : Change) : le MMU publie son mode à son premier état
#endif
    default: {
        const auto d = fsm::deserialize_data<FSMLoadUnloadData>(state->GetData());
        s.progress = d.progress;
        mode = d.mode;
        break;
    }
    }
#if HAS_LOADCELL() && HAS_EXTRUDER_FSENSOR()
    if (phase == Phase::FilamentStuck) {
        s.error = std::to_underlying(ErrCode::ERR_MECHANICAL_STUCK_FILAMENT_DETECTED);
        error_text = find_error(ErrCode::ERR_MECHANICAL_STUCK_FILAMENT_DETECTED).err_text;
    }
#endif
#if HAS_SIDE_FSENSOR() && HAS_EXTRUDER_FSENSOR()
    if (phase == Phase::LoadingObstruction_stoppable || phase == Phase::LoadingObstruction_unstoppable) {
        s.error = std::to_underlying(ErrCode::ERR_MECHANICAL_LOADING_OBSTRUCTION);
        error_text = find_error(ErrCode::ERR_MECHANICAL_LOADING_OBSTRUCTION).err_text;
    }
#endif

    const std::optional<atelier::Request> request = atelier::peek_request();
    s.action = action_of(request, mode, marlin_client::is_printing());
    s.slot = request ? request->slot : no_slot;
#if HAS_MMU2()
    if (!request && s.action == Action::unload) {
        s.slot = filament_memory::loaded_slot().value_or(no_slot); // lancé par Prusa (départ d'une impression) : « Déchargement 2 », la bobine qui sort
    }
#endif
    tracker.feed(s, now_ms);
    if (lost) {
        tracker.cancel_lost(); // l'opération continue : un échec ensuite reste affiché
    }

    // Le son de la phase précédente s'arrête ; celle où Prusa attend l'utilisateur sonne (comme ScreenFilamentChange)
    if (sounded != s.phase) {
        if (sounding) {
            sound::stop();
        }
        sounding = play_phase_sound(phase, tracker.now().action);
        sounded = s.phase;
    }
}

const Sample &now() {
    return tracker.now();
}

const Failure &failure() {
    return tracker.failure();
}

bool shows_pause() {
    return pause != pause_reason::Reason::none && (!tracker.now().active || pause == pause_reason::Reason::mmu_silent);
}

uint8_t serial() {
    return tracker.serial() + pause_count;
}

void failure_text(std::span<char> out) {
    const Failure &f = tracker.failure();
    out[0] = '\0';
    StringBuilder sb(out);
    if (f.error && error_text) {
        sb.append_string_view(_(error_text));
        sb.append_char('\n');
    }
    const char *t = step_text(f.step);
    if (t) {
        std::array<char, 48> step;
        _(t).copyToRAM(step);
        StringViewUtf8Parameters<48> params;
        sb.append_string_view(_("During: %s").formatted(params, step.data()));
    }
    if (f.error) {
        sb.append_string(t ? dot : "");
        sb.append_printf("prusa.io/%05u", unsigned(map_error_code(ErrCode(f.error)))); // le lien de Prusa (sans le QR)
    }
}

void dismiss_failure() {
    tracker.dismiss();
}

bool can_cancel() {
    const Sample &s = tracker.now();
    // Une étape : « Stop » de Prusa, sinon notre « Arrêter » là où il vaut ; pas pendant « Arrêt... » ni « Impossible »
    return s.active && !s.cancelling && !s.refused && !s.ending_purge && cancel_by_of(Phase(s.phase), s.need, s.can_stop, s.action) != CancelBy::none;
}

bool cancel_is_purge() {
    const Sample &s = tracker.now();
    return s.active && cancel_by_of(Phase(s.phase), s.need, s.can_stop, s.action) == CancelBy::purge;
}

void cancel() {
    const Sample &s = tracker.now();
    if (!s.active || s.cancelling) {
        return; // fini, ou déjà en cours d'annulation (le bouton n'est plus là)
    }
    // UI-01 : la phase de l'instant, pas celle du bandeau (Marlin ignore un « Stop » pour une autre phase que la sienne)
    const auto state = marlin_vars().peek_fsm_states([](const fsm::States &st) { return st[ClientFSM::Load_unload]; });
    if (!state) {
        return; // finie entre-temps
    }
    const Phase phase = GetEnumFromPhaseIndex<Phase>(state->GetPhase());
    const bool can_stop = takes_stop(phase);
    const uint32_t now_ms = ticks_ms();
    switch (press.press(cancel_by_of(phase, need_of(phase), can_stop, s.action), std::to_underlying(phase), now_ms)) {
    case CancelPress::Send::stop:
        marlin_client::FSM_response(FSMAndPhase(phase), Response::Stop);
        break;
    case CancelPress::Send::own:
        if (marlin_client::is_printing()) {
            marlin_client::print_abort(); // MMU muet pendant le déchargement de l'aperçu : sans lui, l'impression partirait, filament dans la buse
        }
        if (!lc::instance.request()) {
            press.refuse(now_ms);
        }
        break;
    case CancelPress::Send::nothing:
        break; // « Impossible d'arrêter » au prochain passage
    }
    limiter.reset(); // le bandeau le dit au prochain tour, sans attendre 50 ms
}

void respond(Response response) {
    const Sample &s = tracker.now();
    if (!s.active || response == Response::_none) {
        return;
    }
    if (response == Response::Stop) {
        // Depuis une erreur, l'arrêt laisse l'échec affiché ; ailleurs c'est une annulation (pas un échec)
        if (s.need == Need::fix) {
            stop_on_error = true;
        } else {
            press.sent(s.phase);
        }
    }
    marlin_client::FSM_response(FSMAndPhase(Phase(s.phase)), response);
}

} // namespace od3d::op_status
