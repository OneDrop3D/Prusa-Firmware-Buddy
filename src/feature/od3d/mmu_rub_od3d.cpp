/// @file
#include "mmu_rub_od3d.hpp"
#include "mmu_speed_od3d.hpp"

#include <algorithm>
#include <atomic>
#include <span>
#include <utility>

#include <common/marlin_vars.hpp>
#include <config_store/store_instance.hpp>
#include <feature/prusa/MMU2/mmu2_mk4.h>
#include <fsm/filament_change_phases.hpp>
#include <Marlin/src/module/planner.h>
#include <timing.h>

namespace od3d::mmu_rub {

namespace {

    Measurement measurement;
    std::atomic<uint16_t> revisions = 0;
    std::atomic<bool> running = false;
    std::atomic<bool> stop_requested = false;
    std::atomic<uint16_t> mark_requests = 0; ///< appuis sur « J'entends frotter » (fil de l'interface)

    // Fil de Marlin seulement (measure() et step())
    std::array<Times, max_cycles> kept; ///< temps des cycles gardés, hors de la pile de Marlin
    Tracker tracker;
    bool armed = false; ///< un cycle tourne : step() suit le MMU et note les appuis
    uint16_t marks_seen = 0; ///< appuis déjà notés
    uint32_t screen_read_ms = 0; ///< dernière lecture de l'écran d'erreur

    void publish() {
        ++revisions;
    }

    Result finish(Result result) {
        measurement.result = result;
        stop_requested = false; // à la fin, pas au départ (comme N4, ECR-6) : un arrêt demandé en file vaut pour ce test
        running = false;
        publish();
        return result;
    }

    Phase phase_of(::ProgressCode code) {
        switch (code) {
        case ::ProgressCode::FeedingToFinda:
            return Phase::selector;
        case ::ProgressCode::FeedingToFSensor:
            return Phase::extruder;
        case ::ProgressCode::UnloadingToFinda:
            return Phase::unload;
        case ::ProgressCode::FeedingToBondtech:
            return Phase::tube;
        default:
            return Phase::other;
        }
    }

    /// L'erreur de l'écran ouvert (M1). Celle de l'imprimante (LOAD_TO_EXTRUDER_FAILED, le filament n'entre pas dans
    /// l'extrudeur) laisse le MMU sans erreur
    ErrorSeen error_of(::ErrorCode code) {
        switch (code) {
        case ::ErrorCode::OK:
        case ::ErrorCode::RUNNING:
        case ::ErrorCode::LOAD_TO_EXTRUDER_FAILED:
        case ::ErrorCode::FINDA_DIDNT_SWITCH_OFF:
        case ::ErrorCode::FSENSOR_DIDNT_SWITCH_ON:
        case ::ErrorCode::FSENSOR_DIDNT_SWITCH_OFF:
        case ::ErrorCode::STALLED_PULLEY:
        case ::ErrorCode::MOVE_PULLEY_FAILED:
            return ErrorSeen::load;
        default:
            return ErrorSeen::other;
        }
    }

    /// B2 : l'écran d'erreur du MMU est-il ouvert ? Comme MMU2::CheckErrorScreenUserInput (même fil), toutes les 100 ms
    /// au plus. Une reprise que le MMU fait seul (RetryIfPossible) n'ouvre pas l'écran
    ErrorSeen error_screen(uint32_t now) {
        if (now - screen_read_ms < 100) {
            return ErrorSeen::none;
        }
        screen_read_ms = now;
        const bool open = marlin_vars().peek_fsm_states([](const fsm::States &states) {
            return states.is_active(ClientFSM::Load_unload) && states[ClientFSM::Load_unload]->GetPhase() == std::to_underlying(PhasesLoadUnload::MMU_ERRWaitingForUser);
        });
        return open ? error_of(MMU2::mmu2.MMUCurrentErrorCode()) : ErrorSeen::none;
    }

    Result refused(mmu_speed::Result r) {
        using R = mmu_speed::Result;
        switch (r) {
        case R::refused_printing:
            return Result::refused_printing;
        case R::refused_sensor:
            return Result::refused_sensor;
        case R::refused_extruder:
            return Result::refused_extruder;
        case R::refused_selector:
            return Result::refused_selector;
        default:
            return Result::refused_mmu;
        }
    }

} // namespace

const Measurement &last() {
    return measurement;
}

uint16_t revision() {
    return revisions;
}

bool is_running() {
    return running;
}

bool stopping() {
    return stop_requested;
}

void mark() {
    ++mark_requests;
}

void request_stop() {
    stop_requested = true;
}

Result measure(uint8_t slot, uint8_t cycles) {
    measurement = Measurement { .result = Result::running, .slot = slot, .cycles = std::clamp(cycles, min_cycles, max_cycles) };
    if (const mmu_speed::Result r = mmu_speed::refusal(slot); r != mmu_speed::Result::none) {
        return finish(refused(r));
    }
    MMU2::MMU2 &mmu = MMU2::mmu2;
    marks_seen = mark_requests; // un appui d'avant le test ne compte pas
    running = true;
    publish();

    Result result = Result::done;
    uint8_t measured = 0; // cycles gardés dans kept
    bool load_error = false;
    for (;;) {
        const mmu_speed::Result check = measurement.done ? mmu_speed::refusal(slot) : mmu_speed::Result::none;
        const Next n = next(measurement.done, measurement.cycles, stop_requested || planner.draining(), check);
        if (n != Next::cycle) {
            result = n == Next::done ? Result::done : n == Next::stopped ? Result::stopped : n == Next::not_back ? Result::not_back : refused(check);
            break;
        }
        // Un cycle : le test de chargement de Prusa, tel quel
        const uint16_t reports = mmu.ErrorReports();
        const uint16_t fails = config_store().mmu2_load_fails.get();
        const uint32_t start = ticks_ms();
        tracker.begin(start);
        armed = true;
        mmu.loading_test(slot);
        armed = false;
        const uint32_t end = ticks_ms();
        tracker.end(end);
        const CycleEnd e = classify(tracker, planner.draining(), mmu.ErrorReports() != reports, config_store().mmu2_load_fails.get() != fails, measurement.done == 0);
        ++measurement.done;
        measurement.retries = uint8_t(std::min<uint32_t>(measurement.retries + e.retries, UINT8_MAX));
        if (e.keep && measured < kept.size()) {
            Times &t = kept[measured++];
            for (uint8_t p = 0; p < timed; ++p) {
                t[p] = uint16_t(std::min<uint32_t>(tracker.ms()[p], UINT16_MAX));
            }
            t[timed] = uint16_t(std::min<uint32_t>(end - start, UINT16_MAX)); // le cycle entier
        }
        measurement.phase = Phase::other;
        if (e.error) {
            ++measurement.errors;
            load_error = e.load_error;
            result = Result::error;
            break;
        }
        publish();
    }
    measurement.report = analyse(std::span(kept.data(), measured), measurement.errors, measurement.retries, measurement.marks.span(),
        mmu_speed::speed_of(mmu_speed::saved()), load_error);
    return finish(result);
}

void step() {
    if (!armed) {
        return;
    }
    const uint32_t now = ticks_ms();
    tracker.sample(phase_of(MMU2::mmu2.Progress()), error_screen(now), now);
    bool changed = tracker.phase() != measurement.phase;
    measurement.phase = tracker.phase();
    // « J'entends frotter » : le cycle en cours et la phase active un peu avant l'appui (M6)
    for (const uint16_t asked = mark_requests; marks_seen != asked; ++marks_seen) {
        measurement.marks.add(Mark { .cycle = uint8_t(measurement.done + 1), .phase = tracker.phase_at(now) });
        changed = true;
    }
    if (changed) {
        publish();
    }
}

} // namespace od3d::mmu_rub
