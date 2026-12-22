/// @file
#include "ptfe_od3d.hpp"
#include "live_od3d.hpp"
#include "ptfe_math_od3d.hpp"
#include "store_od3d.hpp"
#include <option/has_loadcell.h>
#if HAS_LOADCELL() // séries de l'assistant (measure_session_od3d.cpp : cellule de charge et MMU)
    #include "measure_session_od3d.hpp"
#endif

#include <atomic>

#include <feature/filament_sensor/filament_sensors_handler.hpp>
#include <feature/prusa/MMU2/mmu2_mk4.h>
#include <feature/prusa/MMU2/registers.h>
#include <i18n.h>
#include <marlin_server.hpp>
#include <Marlin/src/module/planner.h>

namespace od3d::ptfe {

namespace {

    std::atomic<Result> last_result = Result::none;
    std::atomic<uint16_t> last_measured = 0;
    std::atomic<uint16_t> last_saved = 0;
    std::atomic<uint16_t> last_mmu = 0;
    std::atomic<uint32_t> last_write_packed = 0; ///< demandée << 16 | relue

    // Fil de Marlin seulement (measure() et step())
    bool armed = false;
    bool restore_due = true; ///< une longueur gardée par une mesure coupée est peut-être à remettre (step)
    Tracker tracker;

    FilamentSensorState extruder_sensor() {
        return FSensors_instance().sensor_state(LogicalFilamentSensor::extruder);
    }

    /// Ce qui empêche un chargement, none sinon
    Result refusal(uint8_t slot) {
        if (marlin_server::is_printing()) {
            return Result::refused_printing;
        }
        if (slot >= slots || MMU2::mmu2.State() != MMU2::xState::Active) {
            return Result::refused_mmu;
        }
        switch (extruder_sensor()) {
        case FilamentSensorState::NoFilament:
            return MMU2::mmu2.FindaDetectsFilament() ? Result::refused_selector : Result::none;
        case FilamentSensorState::HasFilament:
            return Result::refused_extruder;
        default:
            return Result::refused_sensor;
        }
    }

    Result finish(Result result, uint16_t measured = 0, uint16_t saved = 0, uint16_t mmu = 0) {
        last_measured = measured;
        last_saved = saved;
        last_mmu = mmu;
        last_result = result;
        return result;
    }

    /// Écrit le registre 0x22 et le relit ; jamais vers un MMU muet, l'attente serait sans fin
    uint16_t write_register(uint16_t mm) {
        constexpr uint8_t reg = uint8_t(MMU2::Register::Bowden_Length);
        MMU2::MMU2 &m = MMU2::mmu2;
        uint16_t mmu = m.BowdenLength();
        if (valid_length(mm) && m.State() == MMU2::xState::Active && m.WriteRegister(reg, mm)) {
            mmu = m.ReadRegister(reg) ? m.GetLastReadRegisterValue() : 0;
        }
        last_write_packed = (uint32_t(mm) << 16) | mmu;
        return mmu;
    }

} // namespace

Status status() {
    return { last_result.load(), last_measured.load(), last_saved.load(), last_mmu.load() };
}

Write last_write() {
    const uint32_t w = last_write_packed.load();
    return { uint16_t(w >> 16), uint16_t(w) };
}

uint16_t write_length(uint16_t mm) {
    const uint16_t mmu = write_register(mm);
    if (mmu == mm) {
        od3d_store().od3d_ptfe_before.set(0); // plus rien à remettre
    }
    return mmu;
}

void forget() {
    finish(Result::none);
}

Result measure(uint8_t slot) {
    if (const Result r = refusal(slot); r != Result::none) {
        return finish(r);
    }
#if HAS_LOADCELL()
    if (session::series_cancelled()) {
        // CALIB-8 : « Annuler » pendant le déchargement qui le précède : rien ne part (le tube ne s'arrête qu'une fois lancé)
        return finish(Result::none);
    }
#endif

    // La longueur d'avant, gardée jusqu'à la fin : coupé ou redémarré en route, le MMU en resterait à 341 mm, le registre est
    // persistant (audit du 22/12, n° 89)
    auto &kept = od3d_store().od3d_ptfe_before;
    if (const uint16_t now = MMU2::mmu2.BowdenLength(); !kept.get() && valid_length(now) && now != min_mm) {
        kept.set(now);
    }
    const uint16_t before = kept.get();
    restore_due = false;
    // Tout le trajet au-delà de 341 mm se fait lentement : jamais d'erreur « capteur trop tôt », et la poulie est lue
    // pendant l'avance lente. L'avance rapide est celle relue : si le MMU n'a pas pris 341, la distance reste juste.
    const uint16_t fast = write_register(min_mm);
    if (!valid_length(fast)) {
        restore_due = true;
        return finish(Result::refused_mmu);
    }
    finish(Result::running);
    live::set(N_("MMU pushes slot %d to the head sensor and back"), slot + 1);
    Tracker::Outcome o {};
    for (uint8_t load = 0; load < loads; ++load) {
        if (const Result r = refusal(slot); r != Result::none) {
            o = { r, 0, 0 }; // pas revenu au MMU après le premier chargement, ou MMU redémarré
            break;
        }
        tracker = {};
        armed = true;
        MMU2::mmu2.loading_test(slot); // Prusa : charge jusqu'aux engrenages puis décharge vers le MMU, erreurs comprises
        armed = false;
        // Coupure de courant : Prusa rend la main comme si c'était fini ; ni second chargement, ni longueur gardée
        const Tracker::Outcome again = planner.draining() ? Tracker::Outcome { Result::interrupted, 0, 0 } : tracker.outcome(fast);
        o = load ? shortest(o, again) : again;
        if (o.result != Result::saved) {
            break;
        }
    }
    if (o.result != Result::saved) {
        // Échec : l'ancienne longueur revient ; MMU qui redémarre (« Annuler » sur son erreur) : dès qu'il répond (step)
        restore_due = before && write_length(before) != before;
        return finish(o.result, o.measured_mm);
    }
    const uint16_t mmu = write_length(o.saved_mm);
    restore_due = mmu != o.saved_mm; // pas prise : l'ancienne plutôt que 341 mm
    return finish(mmu == o.saved_mm ? Result::saved : Result::not_applied, o.measured_mm, o.saved_mm, mmu);
}

void step() {
    if (armed) {
        tracker.sample(MMU2::mmu2.Progress() == ::ProgressCode::FeedingToFSensor, MMU2::mmu2.PulleyPosition(), extruder_sensor() == FilamentSensorState::HasFilament);
    } else if (restore_due && MMU2::mmu2.State() == MMU2::xState::Active && marlin_server::printer_idle() && !marlin_server::is_processing()) {
        restore_due = false; // une fois : refusée par le MMU, elle attend le prochain démarrage
        if (const uint16_t before = od3d_store().od3d_ptfe_before.get()) {
            marlin_server::enqueue_gcode_printf("M1999 L%u", unsigned(before));
        }
    }
}

} // namespace od3d::ptfe
