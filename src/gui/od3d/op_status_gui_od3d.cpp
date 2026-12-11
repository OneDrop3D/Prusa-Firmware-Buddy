/// @file
#include "op_status_gui_od3d.hpp"
#include "atelier_od3d.hpp"

#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>
#include <common/fsm_base_types.hpp>
#include <common/marlin_vars.hpp>
#include <error_codes.hpp>
#include <feature/od3d/load_cancel_od3d.hpp>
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
    bool stop_sent = false; ///< « Stop » de Prusa envoyé par cancel() ou une réponse pendant une étape ou une question
    bool stop_on_error = false; ///< « Stop » répondu à une erreur : l'opération s'arrête depuis l'erreur
    std::optional<uint16_t> sounded; ///< dernière phase vue, son bip joué (rien : pas d'opération)
    bool sounding = false; ///< cette phase a sonné : son son s'arrête avec elle

    constexpr const char *dot = " \xC2\xB7 ";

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

const char *step_text(uint16_t phase) {
    switch (Phase(phase)) {
    case Phase::initial:
        return N_("Finishing buffered gcodes");
    case Phase::ChangingTool:
        return N_("Changing tool");
    case Phase::Parking_stoppable:
    case Phase::Parking_unstoppable:
        return N_("Parking");
    case Phase::WaitingTemp_stoppable:
    case Phase::WaitingTemp_unstoppable:
        return N_("Waiting for temperature");
    case Phase::Ramming_stoppable:
    case Phase::Ramming_unstoppable:
        return N_("Ramming");
    case Phase::Unloading_stoppable:
    case Phase::Unloading_unstoppable:
        return N_("Unloading");
    case Phase::IsFilamentUnloaded:
        return N_("Was filament unload successful?");
    case Phase::FilamentNotInFS:
        return N_("Please remove filament from filament sensor.");
    case Phase::ManualUnload_continuable:
    case Phase::ManualUnload_uncontinuable:
        return N_("Please open idler and remove filament manually");
    case Phase::UserPush_stoppable:
    case Phase::UserPush_unstoppable:
        return N_("Push the filament into the extruder and then, while still pushing, press CONTINUE.");
    case Phase::MakeSureInserted_stoppable:
    case Phase::MakeSureInserted_unstoppable:
    case Phase::AwaitingFilament_stoppable:
    case Phase::AwaitingFilament_unstoppable:
        return N_("Make sure the filament is inserted through the sensor.");
    case Phase::Inserting_stoppable:
    case Phase::Inserting_unstoppable:
    case Phase::LoadingToGears_stoppable:
    case Phase::LoadingToGears_unstoppable:
        return N_("Inserting");
    case Phase::IsFilamentInGear:
        return N_("Is filament in extruder gear?");
    case Phase::Ejecting_stoppable:
    case Phase::Ejecting_unstoppable:
        return N_("Ejecting");
    case Phase::Loading_stoppable:
    case Phase::Loading_unstoppable:
        return N_("Loading to nozzle");
    case Phase::Purging_stoppable:
    case Phase::Purging_unstoppable:
        return N_("Purging");
    case Phase::IsColor:
    case Phase::IsColorPurge:
        return N_("Is color correct?");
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
        return N_("There is filament usage to be written to the OpenPrintTag. Make sure the spool is close to the NFC reader.");
#endif
#if HAS_INDX()
    case Phase::FilamentCalibrationFailed:
        return N_("Make sure the filament is properly inserted.");
#endif
#if HAS_MMU2()
    case Phase::LoadFilamentIntoMMU:
        return N_("Press CONTINUE and push filament into MMU.");
    case Phase::MMU_EngagingIdler:
    case Phase::MMU_ERREngagingIdler:
        return N_("Engaging idler");
    case Phase::MMU_DisengagingIdler:
    case Phase::MMU_ERRDisengagingIdler:
        return N_("Disengaging idler");
    case Phase::MMU_UnloadingToFinda:
        return N_("Unloading to FINDA");
    case Phase::MMU_UnloadingToPulley:
        return N_("Unloading to pulley");
    case Phase::MMU_FeedingToFinda:
        return N_("Feeding to FINDA");
    case Phase::MMU_FeedingToBondtech:
        return N_("Feeding to drive gear");
    case Phase::MMU_FeedingToNozzle:
        return N_("Feeding to nozzle");
    case Phase::MMU_AvoidingGrind:
        return N_("Avoiding grind");
    case Phase::MMU_FinishingMoves:
        return N_("Finishing moves");
    case Phase::MMU_ERRInternal:
        return N_("ERR Internal");
    case Phase::MMU_ERRHelpingFilament:
        return N_("ERR Helping filament");
    case Phase::MMU_ERRTMCFailed:
        return N_("ERR TMC failed");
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
        return N_("Returning selector");
    case Phase::MMU_ParkingSelector:
        return N_("Parking selector");
    case Phase::MMU_EjectingFilament:
        return N_("Ejecting filament");
    case Phase::MMU_RetractingFromFinda:
        return N_("Retracting from FINDA");
    case Phase::MMU_Homing:
        return N_("Homing");
    case Phase::MMU_MovingSelector:
        return N_("Moving selector");
    case Phase::MMU_FeedingToFSensor:
        return N_("Feeding to fsensor");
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
        return N_("ERR HW test failed");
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
        alone = N_("Loading filament");
        break;
    case Action::unload:
        with_slot = N_("Unloading %d");
        alone = N_("Unloading filament");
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
        alone = N_("Reloading filament");
        break;
    case Action::preload:
        with_slot = N_("Preloading %d");
        alone = N_("Preloading the MMU");
        break;
    case Action::preload_all:
        alone = N_("Preloading the MMU");
        break;
    case Action::eject:
        with_slot = N_("Ejecting %d");
        alone = N_("Ejecting filament");
        break;
    case Action::cut:
        with_slot = N_("Cutting %d");
        alone = N_("Cutting filament");
        break;
    case Action::tool_change:
        alone = N_("Changing tool"); // shortcut: l'outil visé n'est pas publié par Prusa, sans numéro tant qu'il ne l'est pas
        break;
    }
    if (with_slot && slot != no_slot) {
        StringViewUtf8Parameters<4> params;
        _(with_slot).formatted(params, slot + 1).copyToRAM(out);
    } else {
        _(alone).copyToRAM(out);
    }
}

void text(std::span<char> out) {
    out[0] = '\0';
    const Sample &s = tracker.now();
    const Failure &f = tracker.failure();
    StringBuilder sb(out);
    std::array<char, 32> action;
    uint16_t step = 0;
    if (s.active && s.need != Need::fix) {
        if (s.cancelling) {
            sb.append_string_view(_("Cancelling..."));
        } else {
            action_text(action, s.action, s.slot);
            sb.append_string(action.data());
        }
        step = s.phase;
    } else if (f.shown()) {
        // Une erreur en cours (elle vient d'être retenue) ou la dernière action échouée : l'étape d'avant l'erreur
        action_text(action, f.action, f.slot);
        StringViewUtf8Parameters<32> params;
        sb.append_string_view(_("%s failed").formatted(params, action.data()));
        step = f.step;
    } else {
        return;
    }
    if (const char *t = step_text(step)) {
        sb.append_string(dot);
        sb.append_string_view(_(t));
    }
}

void gui_step() {
#if HAS_LOADCELL() && HAS_MMU2()
    pa::gui_step(); // le message de la mesure automatique du PA, traduit ici plutôt que dans le fil de Marlin
#endif
    const uint32_t now_ms = ticks_ms();
    if (!limiter.check(now_ms)) {
        return;
    }
    const auto state = marlin_vars().peek_fsm_states([](const fsm::States &s) { return s[ClientFSM::Load_unload]; });
    Sample s;
    if (!state) {
        stop_sent = stop_on_error = false;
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
    const PhaseResponses &available = ClientResponses::get_available_responses(FSMAndPhase(phase));
    s.can_stop = std::ranges::find(available, Response::Stop) != available.end();
    s.cancelling = lc::instance.cancelling() || stop_sent;
    s.stopped = stop_on_error;

    std::optional<LoadUnloadMode> mode;
    switch (phase) {
#if HAS_MMU2()
    case Phase::MMU_ERRWaitingForUser:
        // Un pointeur vers l'erreur, pas FSMLoadUnloadData (comme island::take) ; ses boutons ne sont pas ceux de la phase
        s.error = std::to_underlying(fsm::deserialize_data<const MMU2::MMUErrDesc *>(state->GetData())->err_code);
        s.can_stop = false;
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
    }
#endif
#if HAS_SIDE_FSENSOR() && HAS_EXTRUDER_FSENSOR()
    if (phase == Phase::LoadingObstruction_stoppable || phase == Phase::LoadingObstruction_unstoppable) {
        s.error = std::to_underlying(ErrCode::ERR_MECHANICAL_LOADING_OBSTRUCTION);
    }
#endif

    const std::optional<atelier::Request> request = atelier::peek_request();
    s.action = action_of(request, mode, marlin_client::is_printing());
    s.slot = request ? request->slot : no_slot;
    tracker.feed(s, now_ms);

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

uint8_t serial() {
    return tracker.serial();
}

void dismiss_failure() {
    tracker.dismiss();
}

bool can_cancel() {
    const Sample &s = tracker.now();
    // Une étape : « Stop » de Prusa, sinon notre « Annuler » là où il vaut (même règle que ScreenLoadUnload)
    return s.active && !s.cancelling && s.need == Need::none
        && (s.can_stop || own_cancel_allowed(s.need, s.can_stop, lc::instance.available(), s.action == Action::unload, Phase(s.phase) == Phase::WaitingTemp_stoppable || Phase(s.phase) == Phase::WaitingTemp_unstoppable));
}

void cancel() {
    if (!can_cancel()) {
        return;
    }
    const Sample &s = tracker.now();
    if (s.can_stop) {
        marlin_client::FSM_response(FSMAndPhase(Phase(s.phase)), Response::Stop);
        stop_sent = true;
    } else {
        lc::instance.request();
    }
}

void respond(Response response) {
    const Sample &s = tracker.now();
    if (!s.active || response == Response::_none) {
        return;
    }
    if (response == Response::Stop) {
        // Depuis une erreur, l'arrêt laisse l'échec affiché ; ailleurs c'est une annulation (pas un échec)
        (s.need == Need::fix ? stop_on_error : stop_sent) = true;
    }
    marlin_client::FSM_response(FSMAndPhase(Phase(s.phase)), response);
}

} // namespace od3d::op_status
