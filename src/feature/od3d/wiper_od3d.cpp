/// @file
#include "wiper_od3d.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>

#include <cleaner_zigzag.hpp>
#include <common/marlin_server.hpp>
#include <common/marlin_vars.hpp>
#include <config_store/store_instance.hpp>
#include <feature/ceiling_clearance/ceiling_clearance.hpp>
#include <feature/od3d/away_od3d.hpp>
#include <feature/od3d/origin_check_od3d.hpp>
#include <feature/od3d/store_od3d.hpp>
#include <feature/od3d/stylo_od3d.hpp>
#include <feature/print_status_message/print_status_message_guard.hpp>
#include <feature/prusa/crash_recovery.hpp>
#include <feature/prusa/e-stall_detector.h>
#include <gcode/gcode.h>
#include <mapi/motion.hpp>
#include <mapi/parking.hpp>
#include <Marlin.h>
#include <module/motion.h>
#include <module/planner.h>
#include <module/stepper.h>
#include <module/temperature.h>
#include <nozzle_cleaner_lite.hpp>
#include <option/has_emergency_stop.h>
#include <printers.h>
#include <timing.h>
#include <tool_index.hpp>
#if HAS_EMERGENCY_STOP()
    #include <feature/emergency_stop/emergency_stop.hpp>
#endif

namespace od3d::wiper {

namespace {

    constexpr bool large = PRINTER_IS_PRUSA_COREONEL();

    constexpr float above_print_mm = 5.f; ///< au-dessus de la pièce pour tout trajet en X et Y
    constexpr float above_wiper_mm = 10.f;
    constexpr float above_contact_mm = 2.f;
    constexpr float probe_from_mm = 15.f; ///< brosse de Prusa : elle est palpée depuis cette hauteur
    constexpr float retract_mm = 1.f; ///< en plus de la rétraction du fichier
    constexpr feedRate_t retract_mm_s = 35.f;
    constexpr feedRate_t travel_mm_s = 150.f;
    constexpr feedRate_t z_mm_s = 12.f;
    constexpr feedRate_t rub_mm_s = 100.f;
    constexpr float rub_acceleration = 5000.f; ///< celle de Prusa sur sa brosse
    constexpr float release_height_mm = 15.f; ///< la tête se mesure au-dessus de l'essuyeur

    Trigger trigger; ///< fil de Marlin
    std::atomic<uint16_t> every = 0; ///< couches entre deux nettoyages de l'impression en cours
    std::atomic<Result> result = Result::none;
    std::atomic<Result> cleaning = Result::none;
    std::atomic<uint8_t> changes = 0;
    std::atomic<uint8_t> runs = 0;
    Place located; ///< écrite avant runs, lue après

    void finish(Result r) {
        result = r;
        ++changes;
        ++runs;
        SERIAL_ECHO_START();
        SERIAL_ECHOLNPAIR("Wiper (1: done): ", int(r), " layer: ", int(trigger.layer()));
    }

    /// \returns faux si l'impression s'arrête : plus aucun mouvement
    bool go_z(float z) {
        if (planner.draining()) {
            return false;
        }
        // Par petits pas, comme Prusa : porte ouverte, l'arrêt se fait entre deux. En un seul mouvement, plus de 2 mm parcourus
        // passaient pour une coupure de courant et l'imprimante redémarrait (audit du 25/12, B4)
        const auto from = current_machine_position();
        int steps = 1;
#if HAS_EMERGENCY_STOP()
        steps = std::max(1, int(std::ceil(std::fabs(z - from.z) / buddy::EmergencyStop::max_segment_z_mm)));
#endif
        for (int i = 1; i <= steps && !planner.draining(); ++i) {
            line_to_machine_pos(from.with_z(i == steps ? z : from.z + (z - from.z) * i / steps), z_mm_s);
        }
        planner.synchronize();
        return !planner.draining();
    }

    bool go_xy(float x, float y) {
        if (planner.draining()) {
            return false;
        }
        line_to_machine_pos(current_machine_position().with_xy(x, y), travel_mm_s);
        planner.synchronize();
        return !planner.draining();
    }

    /// Frotte le long de l'essuyeur, d'un bout à l'autre et retour : au milieu de chaque rangée, sinon en zigzag
    void rub(const Saved &s, const Rect &r, bool x, float near, float far) {
        const auto line_to = [&](float along, float across) {
            const auto p = current_machine_position();
            line_to_machine_pos(x ? p.with_xy(along, across) : p.with_xy(across, along), rub_mm_s);
        };
        const float saved_acceleration = planner.user_settings.travel_acceleration;
        const auto accelerate = [](float a) {
            auto u = planner.user_settings;
            u.travel_acceleration = a;
            planner.apply_settings(u);
        };
        accelerate(rub_acceleration);
        if (s.rows) {
            for (uint8_t i = 0; i < s.rows && !planner.draining(); ++i) {
                line_to(near, mm(s.row[i]));
                for (uint8_t n = 0; n < s.passes && !planner.draining(); ++n) {
                    line_to(far, mm(s.row[i]));
                    line_to(near, mm(s.row[i]));
                }
            }
        } else {
            const nozzle_cleaner_lite::Pad pad { near, far, x ? r.y0 : r.x0, x ? r.y1 : r.x1 };
            nozzle_cleaner_lite::ZigZag zigzag { pad, 1.5f, float(ticks_ms() % 1000) / 2000.f };
            for (uint8_t n = 0; n < 2 * s.passes && !planner.draining(); ++n) {
                zigzag.begin_stroke(n % 2 ? near : far);
                while (const auto p = zigzag.next()) {
                    line_to(p->along, p->across);
                }
            }
        }
        planner.synchronize();
        accelerate(saved_acceleration);
    }

    /// Du point d'impression à l'essuyeur ; la buse finit au-dessus (plateau) ou à côté (châssis)
    bool wipe_at(const Saved &s) {
        const Rect r = rect(s);
        const bool x = along_x(r);
        const float near = x ? mm(s.ax) : mm(s.ay), far = x ? mm(s.bx) : mm(s.by);
        const float across = s.rows ? mm(s.row[0]) : x ? (r.y0 + r.y1) / 2
                                                       : (r.x0 + r.x1) / 2;
        if (!go_xy(x ? near : across, x ? across : near)) {
            return false;
        }
        if (s.mount == Mount::bed && !(go_z(mm(s.z) + above_contact_mm) && go_z(mm(s.z) - s.depth / 10.f))) {
            return false;
        }
        rub(s, r, x, near, far);
        return !planner.draining() && (s.mount == Mount::frame || go_z(mm(s.z) + above_wiper_mm));
    }

    /// La brosse de Prusa : sa place, son palpage et ses gestes. Amenée d'abord à probe_from_mm : pas de palpage sur
    /// toute la hauteur de la pièce
    bool wipe_prusa(PhysicalToolIndex tool, bool after_purge) {
        const xy_pos_t p = nozzle_cleaner_lite::touchpoint();
        return go_xy(p.x, p.y) && go_z(probe_from_mm)
            && nozzle_cleaner_lite::is_available() // changée d'essuyeur pendant le trajet : clean() arrêterait l'imprimante
            && nozzle_cleaner_lite::clean({
                .cleaning_temp = thermalManager.degTargetHotend(tool),
                .probe_temp = std::nullopt,
                .cooldown = false,
                .keep_target = false,
                .reuse_height = after_purge,
            })
            && !planner.draining();
    }

    /// bed_empty : à la demande, l'utilisateur a confirmé que le plateau est vide (après un redémarrage, l'imprimante ne sait
    /// plus ce qui est dessus). after_purge : clean_after_purge
    Result clean(bool bed_empty, bool after_purge = false) {
        const Saved s = settings();
        if (!placed(s) || (s.kind == Kind::prusa && !nozzle_cleaner_lite::is_available())) {
            return Result::not_placed;
        }
        planner.synchronize();
        const auto tool = PhysicalToolIndex::currently_selected_opt();
        if (planner.draining() || !tool) {
            return Result::failed;
        }
        const float top = bed_empty ? 0.f : after_purge ? planner.max_printed_z // fin de l'impression : le plateau est déjà descendu
                                                        : std::max(planner.max_printed_z, current_position.z);
        const xy_pos_t touch = nozzle_cleaner_lite::touchpoint();
        const Rect r = rect(s);
        // Brosse de Prusa : 3 mm de large, de 1,5 mm devant à 3 mm derrière son point de palpage
        const bool prusa = s.kind == Kind::prusa;
        const Refusal refusal = check(s.mount, prusa ? touch.y - 1.5f : r.y0, prusa ? touch.y + 3.f : r.y1,
            prusa ? lowest_mm : mm(s.z) - s.depth / 10.f, trigger.printed(), top, Z_CEILING_CLEARANCE, large);
        if (refusal != Refusal::none) {
            return refusal == Refusal::ceiling ? Result::ceiling : refusal == Refusal::print_near ? Result::print_near
                                                                                                  : Result::not_placed;
        }

        // Au-dessus de toute la pièce avant tout trajet, aussi pour un essuyeur du châssis : objets imprimés l'un après l'autre
        const float back_z = current_machine_position().z;
        const float travel_z = std::max(top, back_z) + above_print_mm;
        if (travel_z > mapi::max_park_z(back_z)) { // la fin de la course perd des pas : la buse reviendrait trop bas
            return Result::ceiling;
        }

        const AwayFromPrint away; // une coupure de courant garde le point d'impression, pas l'essuyeur (audit du 22/12, n° 2)
        std::optional<buddy::CeilingClearanceCheckDisabler> no_ceiling;
        if (bed_empty) {
            no_ceiling.emplace(); // max_printed_z est celle de la pièce d'avant, retirée du plateau (audit du 22/12, n° 66)
        }
        PrintStatusMessageGuard status;
        status.update<PrintStatusMessage::nozzle_cleaner_lite>({});
        BlockEStallDetection no_stall; // ni filament coincé, ni choc : c'est l'essuyeur
        Crash_Temporary_Deactivate no_crash;

        const xyze_pos_t back = current_position;
        const feedRate_t saved_feedrate = feedrate_mm_s;
        const bool hot = !after_purge && !thermalManager.tooColdToExtrude(*tool);
        if (hot) {
            mapi::extruder_move(-retract_mm, retract_mm_s);
        }
        const bool ok = go_z(travel_z) && (prusa ? wipe_prusa(*tool, after_purge) : wipe_at(s));

        // Le retour se fait aussi après un palpage manqué : la pièce redescend avant tout trajet en X et Y
        if (planner.draining() || !go_z(travel_z)) {
            return Result::failed;
        }
        do_blocking_move_to_xy(back.x, back.y, travel_mm_s);
        do_blocking_move_to_z(back.z, z_mm_s, Segmented::yes);
        if (hot && !planner.draining()) {
            mapi::extruder_move(retract_mm, retract_mm_s);
            planner.synchronize();
        }
        feedrate_mm_s = saved_feedrate;
        return ok && !planner.draining() ? Result::done : Result::failed;
    }

    /// Distance de la tête à la butée de l'axe, en la poussant doucement contre elle ; NAN si la butée n'a pas été vue
    float to_stop(AxisEnum axis) {
        const float from = current_position[axis];
        const float length = 1.2f * (base_max_pos(axis) - base_min_pos(axis));
        const bool hit = do_homing_move(axis, home_dir(axis) * length);
        return hit && !planner.draining() ? std::abs(current_position[axis] - from) : NAN;
    }

    /// Moteurs coupés, la tête a été posée à la main : les moteurs n'ont pas de codeur, sa place se mesure par la
    /// distance jusqu'aux deux butées ; l'origine est refaite et la tête y revient, plateau plus bas.
    /// shortcut: butées vues à la vitesse rapide, sans le second passage lent de G28 ; l'utilisateur ajuste avec les flèches
    Result measure() {
        if (axes_need_homing(_BV(Z_AXIS))) {
            return Result::not_homed;
        }
        const float back_z = current_machine_position().z;
        if (!go_z(std::min(back_z + release_height_mm, mapi::max_park_z(back_z)))) {
            return Result::failed;
        }
        // Y d'abord, puis assez loin du levier des aérations avant X, comme G28 (audit du 22/12, n° 68)
        const float dy = to_stop(Y_AXIS);
        if (std::isnan(dy)) {
            return Result::failed;
        }
#ifdef HOMING_PREEMPTIVE_MOVE_Y
        do_homing_move(Y_AXIS, HOMING_PREEMPTIVE_MOVE_Y - base_home_pos(Y_AXIS)); // depuis la butée ; G28 Y prendrait aussi l'origine de X
#endif
        const float dx = to_stop(X_AXIS);
        if (std::isnan(dx) || !GcodeSuite::G28_no_parser(true, true, false)) {
            return Result::failed;
        }
        const float x = base_home_pos(X_AXIS) - home_dir(X_AXIS) * dx;
        const float y = base_home_pos(Y_AXIS) - home_dir(Y_AXIS) * dy;
        if (x < X_MIN_POS - 1 || x > X_MAX_POS + 1 || y < Y_MIN_POS - 1 || y > Y_MAX_POS + 1) {
            return Result::failed;
        }
        return go_xy(std::clamp<float>(x, X_MIN_POS, X_MAX_POS), std::clamp<float>(y, Y_MIN_POS, Y_MAX_POS)) ? Result::done : Result::failed;
    }

    /// Place de la buse gardée dans les réglages
    Result save_point(Action action) {
        if (axes_need_homing(action == Action::height ? _BV(Z_AXIS) : _BV(X_AXIS) | _BV(Y_AXIS))) {
            return Result::not_homed;
        }
        planner.synchronize();
        const auto p = current_machine_position();
        Saved s = settings();
        switch (action) {
        case Action::corner_a:
            s.ax = to_saved(p.x);
            s.ay = to_saved(p.y);
            s.known |= Saved::corner_a;
            s.rows = 0; // relevées pour les anciens coins
            break;
        case Action::corner_b:
            s.bx = to_saved(p.x);
            s.by = to_saved(p.y);
            s.known |= Saved::corner_b;
            s.rows = 0;
            break;
        case Action::height:
            s.z = to_saved(p.z);
            s.known |= Saved::height;
            break;
        default:
            if (!add_row(s, { p.x, p.y })) {
                return Result::failed;
            }
            break;
        }
        set_settings(s);
        return Result::done;
    }

} // namespace

Saved settings() {
    Saved s = od3d_store().od3d_wiper.get();
    if (s.kind == Kind::prusa && !nozzle_cleaner_lite::is_available()) {
        s.kind = Kind::none; // retirée dans Réglages › Matériel : le même réglage (audit du 22/12, n° 6)
    }
    return s;
}

void set_settings(const Saved &s) {
    od3d_store().od3d_wiper.set(s);
    every = placed(s) ? s.every : 0;
    ++changes;
}

void brush_changed() {
    if (!nozzle_cleaner_lite::is_available()) {
        set_brush_shift({}); // la prochaine sera peut-être mieux posée
    }
    const Saved s = settings();
    set_settings(s.kind == Kind::none && nozzle_cleaner_lite::is_available() ? with_preset(s, Kind::prusa) : s);
}

Result last_result() {
    return result;
}

Result last_cleaning() {
    return cleaning;
}

uint8_t revision() {
    return changes;
}

uint8_t run_count() {
    return runs;
}

Place place() {
    return located;
}

BrushShift brush_shift() {
    return od3d_store().od3d_brush_shift.get();
}

void set_brush_shift(BrushShift shift) {
    if (shift != brush_shift()) {
        od3d_store().od3d_brush_shift.set(shift);
    }
}

void on_print_start(bool from_start) {
    origin_check::on_print_start();
    nozzle_cleaner_lite::forget_height();
    trigger.reset();
    if (!from_start) {
        trigger.forget_printed();
    }
    const Saved s = settings();
    every = placed(s) && !stylo::fichier() ? s.every : 0;
}

void on_print_move(float x0, float y0, float e0, float x1, float y1, float z1, float e1, float bulge) {
    origin_check::on_print_move(x0, y0, e0, x1, y1, z1, e1); // T234 : mêmes mouvements, même attente d'un trajet sûr
    if (trigger.move(x0, y0, e0, x1, y1, z1, e1, every.load(std::memory_order_relaxed), bulge)
        && !marlin_server::inject(GCodeLiteral { "M2031 P" })) { // après ce trajet, avant la ligne suivante du fichier
        trigger.retry();
    }
}

void run(Action action, bool periodic) {
    const bool printing = marlin_vars().print_state.get() == marlin_server::State::Printing;
    if (periodic && !printing) {
        trigger.retry(); // pause demandée entre-temps : au premier trajet sûr après la reprise
        return;
    }
    if (stylo::fichier() || (!periodic && marlin_server::is_printing())) {
        return; // à la main : hors impression seulement
    }
    switch (action) {
    case Action::clean:
        if (periodic && trigger.just_cleaned()) {
            return; // déjà fait à l'arrêt du mode Soigné (audit du 22/12, n° 9)
        }
        cleaning = axes_need_homing() ? Result::not_homed : clean(!periodic);
        if (cleaning == Result::done) {
            trigger.cleaned();
        }
        return finish(cleaning);
    case Action::clear_rows: {
        Saved s = settings();
        s.rows = 0;
        set_settings(s);
        return finish(Result::done);
    }
    case Action::release:
        if (axes_need_homing(_BV(Z_AXIS))) {
            return finish(Result::not_homed);
        }
        planner.synchronize();
        disable_XY();
        set_axis_is_not_at_home(X_AXIS);
        set_axis_is_not_at_home(Y_AXIS);
        return finish(Result::done);
    case Action::measure:
        return finish(measure());
    case Action::locate: {
        if (axes_need_homing()) {
            return finish(Result::not_homed);
        }
        planner.synchronize();
        const auto p = current_machine_position();
        located = { p.x, p.y, p.z };
        return finish(planner.draining() ? Result::failed : Result::done);
    }
    default:
        return finish(save_point(action));
    }
}

void clean_after_purge(bool start) {
    if (settings().kind == Kind::none || axes_need_homing()) {
        return;
    }
    cleaning = clean(start, true);
    ++changes;
}

bool wanted_with_origin_check() {
    return every.load(std::memory_order_relaxed) && !trigger.just_cleaned();
}

} // namespace od3d::wiper
