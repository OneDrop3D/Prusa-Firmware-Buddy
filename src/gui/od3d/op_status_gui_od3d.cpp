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
#include <marlin_client.hpp>
#include <option/has_anfc.h>
#include <option/has_extruder_fsensor.h>
#include <option/has_indx.h>
#include <option/has_loadcell.h>
#include <option/has_mmu2.h>
#include <option/has_side_fsensor.h>
#include <timing.h>
#include <utils/timing/rate_limiter.hpp>
#if HAS_MMU2()
    #include <mmu2/mmu2_error_converter.h>
#endif

namespace od3d::op_status {

namespace {

    using Phase = PhasesLoadUnload;
    using atelier::Op;
    namespace lc = load_cancel;

    Tracker tracker;
    RateLimiter<uint32_t> limiter { 50 };
    bool stop_sent = false; ///< « Stop » de Prusa envoyé par cancel() pendant l'opération en cours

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
#if HAS_ANFC()
    case Phase::OPT_UncommitedUsage:
#endif
#if HAS_INDX()
    case Phase::FilamentCalibrationFailed:
#endif
        return Need::fix;
    default:
        break;
    }
    const PhaseResponses &available = ClientResponses::get_available_responses(FSMAndPhase(phase));
    return std::ranges::any_of(available, [](Response r) { return r != Response::_none && r != Response::Stop; }) ? Need::answer : Need::none;
}

void gui_step() {
    const uint32_t now_ms = ticks_ms();
    if (!limiter.check(now_ms)) {
        return;
    }
    const auto state = marlin_vars().peek_fsm_states([](const fsm::States &s) { return s[ClientFSM::Load_unload]; });
    Sample s;
    if (!state) {
        stop_sent = false;
        tracker.feed(s, now_ms);
        return;
    }

    const Phase phase = GetEnumFromPhaseIndex<Phase>(state->GetPhase());
    s.active = true;
    s.phase = std::to_underlying(phase);
    s.need = need_of(phase);
    const PhaseResponses &available = ClientResponses::get_available_responses(FSMAndPhase(phase));
    s.can_stop = std::ranges::find(available, Response::Stop) != available.end();
    s.cancelling = lc::instance.cancelling() || stop_sent;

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
    if (s.active && response != Response::_none) {
        marlin_client::FSM_response(FSMAndPhase(Phase(s.phase)), response);
    }
}

} // namespace od3d::op_status
