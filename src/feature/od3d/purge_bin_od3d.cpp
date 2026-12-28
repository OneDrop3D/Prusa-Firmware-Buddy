/// @file
#include "purge_bin_od3d.hpp"

#include <algorithm>
#include <cmath>

#include <common/marlin_server.hpp>
#include <common/marlin_vars.hpp>
#include <feature/od3d/away_od3d.hpp>
#include <feature/od3d/store_od3d.hpp>
#include <feature/od3d/stylo_od3d.hpp>
#include <feature/od3d/wiper_od3d.hpp>
#include <feature/prusa/crash_recovery.hpp>
#include <gcode/gcode.h>
#include <gcode/parser.h>
#include <mapi/motion.hpp>
#include <Marlin.h>
#include <module/motion.h>
#include <module/planner.h>
#include <module/temperature.h>
#include <option/has_mmu2.h>
#include <timing.h>
#if HAS_MMU2()
    #include <feature/od3d/filament_memory_od3d.hpp>
#endif

namespace od3d::purge_bin {

namespace {

    constexpr feedRate_t travel_mm_s = 150.f;
    constexpr feedRate_t z_mm_s = 12.f;
    constexpr feedRate_t retract_mm_s = 35.f;
    constexpr float above_file_mm = 5.f; ///< retour à la place du fichier : par au-dessus
    constexpr uint32_t freeze_ms = 2500; ///< ventilateur à fond : le fil durcit, puis casse au lieu de s'étirer
    constexpr float shake_mm = 8.f;
    constexpr feedRate_t shake_mm_s = 200.f;
    constexpr uint8_t shakes = 6;
    constexpr float shake_acceleration = 5000.f; ///< celle de Prusa sur sa brosse

    static_assert(x_min - shake_mm >= X_MIN_POS && x_max + shake_mm <= X_MAX_POS && spot_y >= Y_MIN_POS);

    StartPurge start;
    xyz_pos_t file; ///< là où le fichier croit la tête, tant qu'elle est au-dessus du bac
    float owed = 0; ///< recul à rendre au premier filament que le fichier pousse [mm]
    std::optional<AwayFromPrint> away; ///< coupure de courant : la place du fichier, pas celle du bac

    /// Au-dessus du bac, à une secousse près : un choc pendant elle la recommence
    bool there() {
        const auto s = spot();
        return s && std::abs(current_position.x - s->x) < shake_mm + 1 && std::abs(current_position.y - s->y) < 1.f;
    }

    void forget() {
        start.forget();
        owed = 0;
        away.reset();
    }

    void follow_file(const xyz_pos_t &to) {
        file = to;
        AwayFromPrint::set_position(file);
    }

    /// Le plateau descend avant le trajet, ou remonte après
    void go(float z) {
        const Spot s = *spot();
        do_blocking_move_to_z(std::max(z, current_position.z), z_mm_s, Segmented::yes); // porte ouverte : arrêt entre deux pas
        do_blocking_move_to_xy(s.x, s.y, travel_mm_s);
        do_blocking_move_to_z(z, z_mm_s, Segmented::yes);
    }

    /// Le fil qui pend : durci par le ventilateur, puis secoué au-dessus du bac
    void drop_strand() {
        const uint8_t fan = thermalManager.get_print_fan_speed();
        thermalManager.set_print_fan_speed(255);
        for (const uint32_t from = ticks_ms(); ticks_diff(ticks_ms(), from) < int32_t(freeze_ms) && !planner.draining();) {
            idle(true);
        }
        const float x = current_position.x;
        const auto accelerate = [](float a) {
            auto u = planner.user_settings;
            u.travel_acceleration = a;
            planner.apply_settings(u);
        };
        const float saved = planner.user_settings.travel_acceleration;
        accelerate(shake_acceleration);
        for (uint8_t i = 0; i <= shakes && !planner.draining(); ++i) {
            current_position.x = i == shakes ? x : i % 2 ? x - shake_mm
                                                         : x + shake_mm;
            line_to_current_position(shake_mm_s);
        }
        planner.synchronize();
        accelerate(saved);
        thermalManager.set_print_fan_speed(fan);
    }

    /// La tête revient là où le fichier la croit ; purged : la buse d'abord nettoyée, filament reculé. \returns faux :
    /// interrompu (choc, arrêt, coupure), la ligne sera relue
    bool leave(bool purged) {
        // Un choc : retour à la place du choc, puis la ligne entière ; ses morceaux ne sont pas ceux du fichier. Un filament
        // bloqué ou fini attend la fin de cette ligne (gcode_interrupt)
        crash_s.set_gcode_replay_flags(Crash_s::RECOVER_DEFAULT_FLAGS);
        const feedRate_t feedrate = feedrate_mm_s;
        if (purged) {
            if (owed == 0) {
                const float mm = settings().retract / 10.f;
                if (mapi::extruder_move(-mm, retract_mm_s)) {
                    owed = mm;
                }
                planner.synchronize();
            }
            drop_strand();
            wiper::clean_after_purge(true);
        }
        if (!planner.draining()) {
            do_blocking_move_to_z(std::max(current_position.z, file.z + above_file_mm), z_mm_s, Segmented::yes);
            do_blocking_move_to_xy(file.x, file.y, travel_mm_s);
            do_blocking_move_to_z(file.z, z_mm_s, Segmented::yes);
        }
        feedrate_mm_s = feedrate;
        if (planner.draining()) {
            return false;
        }
        away.reset();
        return true;
    }

} // namespace

Saved settings() {
    return clamped(od3d_store().od3d_purge_bin.get());
}

void set_settings(const Saved &s) {
    od3d_store().od3d_purge_bin.set(clamped(s));
}

std::optional<Spot> spot() {
    const Saved s = settings();
    return s.on ? std::optional(Spot { float(s.x), spot_y }) : std::nullopt;
}

void on_print_start(bool from_start) {
    forget();
    if (from_start && spot() && !stylo::fichier()) {
        start.arm();
    }
}

void on_print_end() {
    forget();
}

bool armed() {
    return start.active() && spot();
}

void arrived(float x, float y, float z) {
    if (armed() && there()) {
        start.arrived();
        away.reset(); // M2030 refait après une pause
        away.emplace();
        follow_file({ x, y, z });
    }
}

bool give_back() {
    if (owed <= 0 || destination.e <= current_position.e) {
        return true;
    }
    // Exécuté avant de lire la suite : un choc sur la ligne d'après le perdrait
    planner.synchronize();
    if (planner.draining()) {
        return false;
    }
    const float e = current_position.e;
    mapi::extruder_move(owed, retract_mm_s);
    planner.synchronize();
    if (planner.draining()) {
        return false;
    }
    owed = 0;
    sync_e_position_to(e); // le fichier ne le compte pas, qu'il soit en E relatif ou absolu
    return true;
}

bool take_move() {
    if (!give_back()) {
        return true;
    }
    if (!start.active()) {
        return false;
    }
    if (start.at_bin()) {
        planner.synchronize(); // rien de la purge n'attend dans la file : une interruption relit la ligne en cours, pas une déjà suivie
        if (planner.draining()) {
            return true;
        }
    }
    if (!start.at_bin() || !there()) { // la tête n'est pas, ou plus, au bac : G28, G29, retour d'un choc
        file = current_position.xyz();
        away.reset();
    }

    const xyz_pos_t from = current_position.xyz();
    const float e = destination.e - current_position.e;
    // Un axe absent de la ligne garde sa place dans le fichier, pas celle du bac
    xyz_pos_t to = file;
    LOOP_XYZ(i) {
        if (parser.seenval(axis_codes[i])) {
            to[i] = GcodeSuite::axis_is_relative(AxisEnum(i)) ? file[i] + destination[i] - from[i] : destination[i];
        }
    }
    const StartPurge before = start;
    /// Interrompu : comme si la ligne n'avait pas été lue
    const auto undo = [&before, was = file] {
        start = before;
        file = was;
    };

    using Do = StartPurge::Do;
    // La purge ne se suit qu'en E relatif et en X, Y, Z absolus, comme les profils de Prusa
    const bool readable = GcodeSuite::axis_is_relative(E_AXIS) && !GcodeSuite::axis_is_relative(X_AXIS) && !GcodeSuite::axis_is_relative(Y_AXIS) && !GcodeSuite::axis_is_relative(Z_AXIS);
    Do what = Do::nothing;
    if (readable && spot()) {
        what = start.move(to != file, e, to.y, to.z, there());
    } else if (to != file) {
        what = start.at_bin() && there() ? Do::back : Do::nothing;
        if (start.at_bin() || e > 0) { // sinon rien n'est encore tracé : le fichier peut repasser en absolu
            start.forget();
        }
    }

    switch (what) {
    case Do::nothing:
        return false;
    case Do::go: {
        crash_s.set_gcode_replay_flags(Crash_s::RECOVER_AXIS_STATE); // place absolue : après un choc, elle est refaite
        const feedRate_t feedrate = feedrate_mm_s;
        planner.synchronize();
        if (!away) {
            away.emplace();
        }
        follow_file(to);
        go(to.z);
        feedrate_mm_s = feedrate;
        if (planner.draining()) {
            undo();
        }
        return true;
    }
    case Do::hold:
        follow_file(to);
        return true;
    case Do::pour: {
        const float speed = pour_mm_s(e, (to - file).magnitude(), feedrate_mm_s);
        float part = e;
#if HAS_MMU2()
        part = filament_memory::start_purge_e(true, false, e, to.y); // même bobine que la dernière fois : purge courte (T70)
#endif
        destination = current_position;
        destination.e += part;
        prepare_move_to(destination, speed, { .move = { .is_printing_move = true } });
        planner.synchronize();
        if (planner.draining()) {
            undo();
        } else {
            follow_file(to);
        }
        return true;
    }
    case Do::back:
    case Do::finish:
        if (!leave(what == Do::finish)) {
            undo();
            return true;
        }
        destination = current_position;
        destination.set(to);
        destination.e += e;
        return !give_back();
    }
    return false;
}

void after_unload() {
    if (!there() || planner.draining() || !(marlin_vars().print_state.get() == marlin_server::State::Printing || marlin_server::aborting_or_aborted())) {
        return;
    }
    const feedRate_t feedrate = feedrate_mm_s;
    planner.synchronize();
    drop_strand();
    wiper::clean_after_purge(false);
    feedrate_mm_s = feedrate;
}

} // namespace od3d::purge_bin
