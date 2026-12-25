/// @file
#include "origin_check_od3d.hpp"

#include <algorithm>
#include <cstring>
#include <string_view>

#include <common/marlin_server.hpp>
#include <common/marlin_vars.hpp>
#include <feature/bedlevel/bedlevel.h>
#include <feature/od3d/away_od3d.hpp>
#include <feature/od3d/feature_marks_od3d.hpp>
#include <feature/od3d/stylo_od3d.hpp>
#include <feature/od3d/wiper_od3d.hpp>
#include <feature/phase_stepping/phase_stepping.hpp>
#include <feature/pressure_advance/pressure_advance_config.hpp>
#include <feature/print_status_message/print_status_message_guard.hpp>
#include <feature/prusa/crash_recovery.hpp>
#include <feature/prusa/e-stall_detector.h>
#include <gcode/queue.h>
#include <mapi/motion.hpp>
#include <mapi/parking.hpp>
#include <Marlin.h>
#include <module/motion.h>
#include <module/planner.h>
#include <module/prusa/corexy_transform.hpp>
#include <module/prusa/homing_corexy.hpp>
#include <module/stepper.h>
#include <module/temperature.h>
#include <option/has_crash_detection.h>
#include <raii/scope_guard.hpp>
#include <tool_index.hpp>

namespace od3d::origin_check {

namespace {

    constexpr float above_print_mm = 5.f;
    constexpr float retract_mm = 1.f; ///< en plus de la rétraction du fichier
    constexpr feedRate_t retract_mm_s = 35.f;
    constexpr feedRate_t travel_mm_s = 150.f;
    constexpr feedRate_t z_mm_s = 12.f;

    // Fil de Marlin
    wiper::Trigger trigger; ///< compte les couches et attend un trajet sûr, comme l'essuyeur
    Report journal;

    /// Pas des moteurs A et B depuis le démarrage : aucune prise d'origine ne les remet à zéro
    ab_steps_t motor_steps() {
        return { stepper.position_from_startup(A_AXIS), stepper.position_from_startup(B_AXIS) };
    }

    void place(const MachinePosXYZE &p) {
        planner.set_machine_position_mm(p);
        set_current_position(to_native_pos(p));
    }

    /// Décalage vu par la mesure fine ; rien si elle échoue ou hésite entre deux cycles. La position reste dans tous les
    /// cas celle que les pas ont comptée.
    std::optional<Shift> measure() {
        planner.synchronize();
        const MachinePosXYZE before = planner.get_machine_position_mm();
        const ab_steps_t from = motor_steps();
        const bool ok = corexy_home_refine(homing_feedrate(A_AXIS), CoreXYCalibrationMode::disallow) && !corexy_home_is_unstable();
        if (planner.draining()) {
            return std::nullopt;
        }
        planner.synchronize();
        const ab_steps_t to = motor_steps();
        const MachinePosXY moved = corexy_ab_to_xy({ to.a - from.a, to.b - from.b });
        MachinePosXYZE counted = planner.get_machine_position_mm();
        const Shift seen { counted.x - (before.x + moved.x), counted.y - (before.y + moved.y) };
        counted.x = before.x + moved.x;
        counted.y = before.y + moved.y;
        counted.e = before.e; // la mesure l'a relu sur les pas, débit compris : l'écart sortait d'un coup au mouvement suivant
        place(counted);
        return ok ? std::optional(seen) : std::nullopt;
    }

    /// Au-dessus de la pièce : au coin, mesure, et correction si elle est confirmée. Mêmes réglages que G28
    void check() {
        const TemporaryBedLevelingState no_leveling(false);
        Motion_Parameters saved;
        saved.save();
        ScopeGuard restore = [&] { saved.load(); };
        Motion_Parameters::reset(true);
        auto s = planner.user_settings;
        s.max_acceleration_mm_per_s2[X_AXIS] = XY_HOMING_ACCELERATION;
        s.max_acceleration_mm_per_s2[Y_AXIS] = XY_HOMING_ACCELERATION;
        s.travel_acceleration = XY_HOMING_ACCELERATION;
#if HAS_CLASSIC_JERK
        s.max_jerk.set(XY_HOMING_JERK, XY_HOMING_JERK);
#endif
        planner.apply_settings(s, true);
        phase_stepping::EnsureSuitableForHoming no_phase_stepping;
        pressure_advance::PressureAdvanceDisabler no_pressure_advance;

        mapi::park({
            .x = base_home_pos(X_AXIS) - XY_HOMING_ORIGIN_OFFSET * X_HOME_DIR,
            .y = base_home_pos(Y_AXIS) - XY_HOMING_ORIGIN_OFFSET * Y_HOME_DIR,
        });

        ++journal.checks;
        auto first = measure();
        if (!first && !planner.draining()) {
            first = measure();
        }
        if (planner.draining() || (first && none(*first))) {
            return;
        }
        const auto second = first ? measure() : std::nullopt;
        if (planner.draining()) {
            return;
        }
        if (!confirmed(first, second)) {
            ++journal.failed;
            return;
        }
        MachinePosXYZE p = planner.get_machine_position_mm();
        p.x += second->x;
        p.y += second->y;
        place(p);
        ++journal.fixed;
        journal.largest_mm = std::max({ journal.largest_mm, std::abs(second->x), std::abs(second->y) });
    }

    /// Le tracé suivant, déjà dans la file, est une paroi visible : la trace de l'arrêt y tomberait (audit du 22/12, n° 65)
    bool visible_wall_next() {
        constexpr std::string_view mark = "M2011 S";
        for (uint8_t i = 0; i < queue.length; ++i) {
            const char *const command = queue.command_buffer[(queue.index_r + i) % BUFSIZE];
            if (strncmp(command, mark.data(), mark.size()) == 0) {
                return command[mark.size()] == '0' + feature_marks::external_wall;
            }
        }
        return false;
    }

} // namespace

const Report &report() {
    return journal;
}

void on_print_start() {
    trigger.reset();
    journal = {};
}

void on_print_move(float x0, float y0, float e0, float x1, float y1, float z1, float e1) {
    const uint16_t every = speed_mode::careful.load(std::memory_order_relaxed) ? every_layers : 0;
    if (!trigger.move(x0, y0, e0, x1, y1, z1, e1, every)) {
        return;
    }
    // Le temps d'une couche, on attend un trajet qui part du remplissage : l'arrêt se fait à son bout, au début du tracé suivant
    // (run() laisse passer ceux qui mènent à une paroi visible)
    const bool wait_infill = (trigger.layer() - 1) % every == 0 && feature_marks::current != feature_marks::infill;
    if (wait_infill || !marlin_server::inject(GCodeLiteral { "M2032" })) {
        trigger.retry();
    }
}

void run() {
    if (!speed_mode::careful || stylo::fichier()) {
        return;
    }
    if (marlin_vars().print_state.get() != marlin_server::State::Printing
#if HAS_CRASH_DETECTION()
        || crash_s.get_state() == Crash_s::REPLAY // corexy_home_refine le refuse
#endif
    ) {
        trigger.retry(); // au premier trajet sûr après la reprise
        return;
    }
    if ((trigger.layer() - 1) % every_layers == 0 && visible_wall_next()) {
        trigger.retry(); // au trajet suivant ; à la couche d'après, tant pis
        return;
    }
    // Origine approximative : la mesure verrait un décalage que la pièce n'a pas. Jamais étalonnée : elle ne peut pas mesurer
    if (!axes_home_level.is_homed({ X_AXIS, Y_AXIS }, AxisHomeLevel::full) || axes_need_homing(_BV(Z_AXIS)) || !corexy_home_is_calibrated()
#ifdef XY_HOMING_MEASURE_SENS_MIN
        || !corexy_sens_is_calibrated()
#endif
    ) {
        return;
    }
    planner.synchronize();
    const auto tool = PhysicalToolIndex::currently_selected_opt();
    if (planner.draining() || !tool) {
        return;
    }
    const xyze_pos_t back = current_position;
    // Au-dessus de toute la pièce : objets imprimés l'un après l'autre
    const float lifted = std::max(planner.max_printed_z, back.z) + above_print_mm;
    if (lifted > mapi::max_park_z(back.z)) { // la fin de la course perd des pas : la buse reviendrait trop bas
        return;
    }

    const AwayFromPrint away; // une coupure de courant garde le point et les réglages de l'impression, pas ceux de la mesure (audit du 22/12, n° 5)
    PrintStatusMessageGuard status;
    status.update<PrintStatusMessage::homing>({});
    BlockEStallDetection no_stall;
    Crash_Temporary_Deactivate no_crash; // la mesure touche les butées, doucement
    const feedRate_t saved_feedrate = feedrate_mm_s;
    const bool hot = !thermalManager.tooColdToExtrude(*tool);
    if (hot) {
        mapi::extruder_move(-retract_mm, retract_mm_s);
    }
    do_blocking_move_to_z(lifted, z_mm_s, Segmented::yes); // porte ouverte : arrêt entre deux pas (B4)
    if (!planner.draining()) {
        check();
    }
    if (!planner.draining() && wiper::wanted_with_origin_check()) {
        wiper::run(wiper::Action::clean, true); // au même arrêt ; il revient au coin
    }
    if (planner.draining()) {
        return;
    }
    do_blocking_move_to_xy(back.x, back.y, travel_mm_s);
    do_blocking_move_to_z(back.z, z_mm_s, Segmented::yes);
    if (hot && !planner.draining()) {
        mapi::extruder_move(retract_mm, retract_mm_s);
        planner.synchronize();
    }
    feedrate_mm_s = saved_feedrate;
    if (!planner.draining()) {
        set_current_position(current_position.with_e(back.e)); // l'arrondi au pas de la mesure ne s'ajoute pas
    }
}

} // namespace od3d::origin_check
