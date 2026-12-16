/// @file
#include "mmu_rub_od3d.hpp"
#include "mmu_speed_od3d.hpp"

#include <algorithm>
#include <atomic>
#include <span>

#include <config_store/store_instance.hpp>
#include <feature/prusa/MMU2/mmu2_mk4.h>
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
    std::array<Times, max_cycles> kept; ///< temps des cycles sans erreur ni réessai, hors de la pile de Marlin
    bool armed = false; ///< un test tourne : step() suit la phase et note les appuis
    uint16_t marks_seen = 0; ///< appuis déjà notés
    std::array<uint32_t, timed> phase_ms {}; ///< cycle en cours : temps par phase chronométrée
    uint32_t phase_since = 0; ///< début de la phase en cours (ticks_ms)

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

    /// Fin de la phase en cours à now : son temps compte si elle est chronométrée
    void close_phase(uint32_t now) {
        if (const uint8_t p = uint8_t(measurement.phase); p < timed) {
            phase_ms[p] += uint32_t(ticks_diff(now, phase_since));
        }
        phase_since = now;
    }

    /// Ce qui empêche un cycle maintenant (les vérifications de N4) ; Result::running : rien
    Result check(uint8_t slot) {
        using R = mmu_speed::Result;
        switch (mmu_speed::refusal(slot)) {
        case R::refused_printing:
            return Result::refused_printing;
        case R::refused_mmu:
            return Result::refused_mmu;
        case R::refused_sensor:
            return Result::refused_sensor;
        case R::refused_extruder:
            return Result::refused_extruder;
        case R::refused_selector:
            return Result::refused_selector;
        default:
            return Result::running;
        }
    }

    /// Un cycle : le test de chargement de Prusa, tel quel. Faux s'il a fini sur une erreur (écran d'erreur du MMU, ou
    /// coupure de courant). Un échec de chargement repris sans erreur est un réessai caché ; sinon, ses temps sont gardés
    bool cycle(uint8_t slot, uint8_t &measured) {
        MMU2::MMU2 &mmu = MMU2::mmu2;
        const uint16_t errors = mmu.ErrorReports();
        const uint16_t fails = config_store().mmu2_load_fails.get();
        const uint32_t start = ticks_ms();
        phase_ms = {};
        phase_since = start;
        measurement.phase = phase_of(mmu.Progress());
        mmu.loading_test(slot);
        const uint32_t end = ticks_ms();
        close_phase(end);
        measurement.phase = Phase::other;
        ++measurement.done;
        if (mmu.ErrorReports() != errors || planner.draining()) {
            ++measurement.errors;
            return false;
        }
        if (const uint16_t retried = uint16_t(config_store().mmu2_load_fails.get() - fails)) {
            measurement.retries = uint8_t(std::min<uint32_t>(measurement.retries + retried, UINT8_MAX));
        } else {
            Times &t = kept[measured++];
            for (uint8_t p = 0; p < timed; ++p) {
                t[p] = uint16_t(std::min<uint32_t>(phase_ms[p], UINT16_MAX));
            }
            t[timed] = uint16_t(std::min<uint32_t>(uint32_t(ticks_diff(end, start)), UINT16_MAX)); // le cycle entier
        }
        return true;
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

void mark() {
    ++mark_requests;
}

void request_stop() {
    stop_requested = true;
}

Result measure(uint8_t slot, uint8_t cycles) {
    measurement = Measurement { .result = Result::running, .slot = slot, .cycles = std::clamp(cycles, min_cycles, max_cycles) };
    if (const Result refused = check(slot); refused != Result::running) {
        return finish(refused);
    }
    marks_seen = mark_requests; // un appui d'avant le test ne compte pas
    running = true;
    armed = true;
    publish();

    Result result = Result::done;
    uint8_t measured = 0; // cycles gardés dans kept
    while (measurement.done < measurement.cycles) {
        if (stop_requested || planner.draining()) {
            result = Result::stopped; // entre deux cycles : le filament est rangé dans le MMU
            break;
        }
        // Avant chaque cycle, les vérifications du départ. Un filament dans l'extrudeur ou le sélecteur n'est pas revenu au
        // MMU : arrêt (sens sûr)
        if (const Result refused = measurement.done ? check(slot) : Result::running; refused != Result::running) {
            result = refused == Result::refused_extruder || refused == Result::refused_selector ? Result::not_back : refused;
            break;
        }
        const bool ok = cycle(slot, measured);
        publish();
        if (!ok) {
            result = Result::error;
            break;
        }
    }
    armed = false;
    measurement.report = analyse(std::span(kept.data(), measured), measurement.errors, measurement.retries,
        std::span(measurement.marks.data(), measurement.marked), mmu_speed::speed_of(mmu_speed::saved()));
    return finish(result);
}

void step() {
    if (!armed) {
        return;
    }
    const Phase phase = phase_of(MMU2::mmu2.Progress());
    bool changed = false;
    if (phase != measurement.phase) {
        close_phase(ticks_ms());
        measurement.phase = phase;
        changed = true;
    }
    // « J'entends frotter » : le cycle en cours et la phase de ce moment
    for (const uint16_t asked = mark_requests; marks_seen != asked; ++marks_seen) {
        if (measurement.marked < max_marks) {
            measurement.marks[measurement.marked++] = Mark { .cycle = uint8_t(measurement.done + 1), .phase = phase };
        }
        changed = true;
    }
    if (changed) {
        publish();
    }
}

} // namespace od3d::mmu_rub
