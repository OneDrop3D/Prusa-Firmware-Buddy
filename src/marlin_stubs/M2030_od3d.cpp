/// @file
/// OneDrop3D (T213) : M2030, départ rapide d'une impression (règles et calculs : feature/od3d/quick_start_od3d.hpp).
/// CORE One seulement. Les étapes sont celles du G-code de départ de PrusaSlicer pour la CORE One MMU3, mêmes G28 et G29,
/// mêmes places, dans un autre ordre.
#include "PrusaGcodeSuite.hpp"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <utility>

#include <common/marlin_server.hpp>
#include <common/marlin_vars.hpp>
#include <common/tool/hotend/hotend.hpp>
#include <feature/nozzle_thermal_compensation/nozzle_thermal_compensation.hpp>
#include <feature/od3d/filament_memory_od3d.hpp>
#include <feature/od3d/hand_temps_od3d.hpp>
#include <feature/od3d/pa_od3d.hpp>
#include <feature/od3d/plate_od3d.hpp>
#include <feature/od3d/preset_priority_od3d.hpp>
#include <feature/od3d/purge_bin_od3d.hpp>
#include <feature/od3d/quick_start_od3d.hpp>
#include <feature/od3d/stylo_od3d.hpp>
#include <feature/print_status_message/print_status_message_guard.hpp>
#include <feature/prusa/crash_recovery.hpp>
#include <feature/safety_timer/safety_timer.hpp>
#include <gcode/gcode.h>
#include <gcode/gcode_parser.hpp>
#include <gcode/queue.h>
#include <i18n.h>
#include <Marlin.h>
#include <marlin_stubs/feature/chamber/M141_M191.hpp>
#include <module/motion.h>
#include <module/planner.h>
#include <module/temperature.h>
#include <timing.h>
#include <tool_index.hpp>

namespace od3d::quick_start {

namespace {

    bool replay = false; ///< fil de Marlin : une pause a interrompu M2030
    bool end_pending = false; ///< fil de Marlin : la mesure du PA est en file, puis M2030 N1

    /// L'impression continue. Arrêt, ou origine ratée (Prusa la refait, puis relit M2030) : faux. Pause demandée, ou chauffe
    /// coupée par une erreur (Prusa met en pause) : faux aussi, et M2030 sera refait à la reprise
    bool goes_on() {
        if (planner.draining() || crash_s.get_state() == Crash_s::TRIGGERED_HOMEFAIL) {
            return false;
        }
        const auto state = marlin_vars().print_state.get();
        if (state != marlin_server::State::Printing && state != marlin_server::State::Finishing_WaitIdle) {
            replay = true;
            return false;
        }
        return true;
    }

    /// Une ligne de G-code ; rien si l'impression s'arrête : jamais une chauffe ni un mouvement de plus
    void run(const char *line) {
        if (goes_on()) {
            GcodeSuite::process_subcommands_now_P(line);
        }
    }

    void run(const char *line, int16_t value) {
        char full[16];
        snprintf(full, sizeof(full), "%s%d", line, int(value));
        run(full);
    }

    void move_to(float x, float y, float z, float speed_mm_min) {
        if (goes_on()) {
            // Comme G29 : position absolue ; après un choc, M2030 est refait, sans revenir d'abord où il était
            crash_s.set_gcode_replay_flags(Crash_s::RECOVER_AXIS_STATE);
            do_blocking_move_to(x, y, z, MMM_TO_MMS(speed_mm_min), Segmented::yes); // porte ouverte : arrêt entre deux pas (audit du 25/12, B4)
        }
    }

    /// Rien ne doit attendre près de la plaque, buse chaude. 15 mm : la hauteur de la place de la purge
    void lift() {
        if (current_position.z < 15) {
            move_to(current_position.x, current_position.y, 15, 10000);
        }
    }

    /// Le plateau chauffe encore : attente jusqu'à ce qu'il reste le temps de nettoyer la buse. Ventilateur et hauteur du
    /// départ de PrusaSlicer pendant cette attente ; file_bed : température du fichier, dont il décide
    [[gnu::noinline]] void wait_bed_near(int16_t file_bed) {
        BedEta eta;
        const auto near = [&eta] {
            return eta.left_ms(ticks_ms(), thermalManager.degBed(), thermalManager.degTargetBed()) <= clean_lead_ms;
        };
        if (near()) {
            Temperature::set_print_fan_speed(0); // refait après une pause, il tournait encore pendant le palpage (audit du 25/12, B8)
            return;
        }
        buddy::SafetyTimerBlocker keep_heating;
        if (file_bed <= 60) {
            Temperature::set_print_fan_speed(70);
        }
        move_to(current_position.x, current_position.y, 40, 10000);
        {
            PrintStatusMessageGuard status;
            while (goes_on() && !near()) {
                status.update<PrintStatusMessage::waiting_for_bed_temp>({ .current = thermalManager.degBed(), .target = float(thermalManager.degTargetBed()) });
                idle(true);
            }
        }
        Temperature::set_print_fan_speed(0); // arrêté avant de toucher le plateau
    }

    struct Run {
        Temps temps;
        bool heating = false; ///< buse déjà lancée vers sa température d'impression

        void heat_to_print() {
            if (!heating) {
                heating = true;
                run("M104 S", filament_memory::start_heat(preset_priority::nozzle_for_print(temps.nozzle), true).target);
            }
        }

        void step(Step s);
    };

    void Run::step(Step s) {
        // Les M104, M109, M140 et M190 lancés d'ici ne passent pas pour des commandes du fichier (GCodeQueue::od3d_from_file) :
        // les préréglages prioritaires et le plateau froid s'appliquent donc ici, sur M2030. Maintien de la buse après la mesure
        // du PA : dans ces commandes, comme d'habitude
        switch (s) {
        case Step::heat:
            run("M140 S", hand_temps::bed_for_print(plate::for_print(preset_priority::bed_for_print(temps.bed))));
            if (temps.chamber && goes_on()) {
                PrusaGcodeSuite::M141_no_parser(preset_priority::chamber_for_print({ .target_temp = buddy::Temperature(*temps.chamber) }));
            }
            run("M104 S", temps.probe);
            return;
        case Step::home:
            if (axes_need_homing(0x07, AxisHomeLevel::full)) { // déjà faite par le fichier : rien
                run("M109 R", temps.probe);
                run("M84 E"); // moteur de l'extrudeur coupé avant de toucher le plateau
                const auto command = marlin_vars().gcode_command.get();
                marlin_vars().gcode_command = marlin_server::Cmd::G28; // un arrêt attend la fin de l'origine (Aborting_Begin)
                run("G28");
                marlin_vars().gcode_command = command;
            }
            if (temps.probe > cool_probe_max) {
                run("M104 S", cool_probe_max); // flexibles, PC, PA : la buse coulerait en attendant le plateau
            }
            return;
        case Step::bed_near:
            wait_bed_near(temps.bed);
            return;
        case Step::clean:
            run("M109 R", temps.probe);
            run("M84 E");
            run("G29 P9 X208 Y-2.5 W32 H4");
            lift(); // il laisse la buse au contact (0,09 mm) : elle marquerait la plaque et se salirait
            return;
        case Step::bed:
            lift(); // plateau déjà presque chaud : la buse est encore à 2 mm, là où l'origine l'a laissée
            run("M190 S", hand_temps::bed_for_print(plate::for_print(preset_priority::bed_for_print(temps.bed))));
            return;
        case Step::soak:
            run("G29 G");
            return;
        case Step::probe:
            run("M109 R", temps.probe);
            run("M84 E");
            run("G29 P1"); // maillage gardé (F44) : 4 points de contrôle s'il convient
            return;
        case Step::purge_zone: {
            namespace ntc = buddy::nozzle_thermal_compensation;
            // Chauffer ici seulement si rien ne peut couler sur le plateau, et si la dilatation est corrigée
            if (ntc::is_enabled() && (filament_memory::extruder_empty() || (filament_memory::start_keeps() && pa::retract_for_start()))) {
                heat_to_print();
            }
            ntc::ProbeAtMeasuredTemperature measured;
            run("M84 E");
            run("G29 P1 X150 Y0 W100 H20 C");
            return;
        }
        case Step::mesh:
            run("G29 P3.2");
            run("G29 P3.13");
            run("G29 A");
            return;
        case Step::park:
            heat_to_print();
#if OD3D_PURGE_BIN()
            if (const auto bin = purge_bin::spot(); bin && purge_bin::armed()) {
                move_to(bin->x, bin->y, 15, 4800);
                purge_bin::arrived(249, -2.5f, 15);
                return;
            }
#endif
            move_to(249, -2.5f, 15, 4800);
            return;
        case Step::nozzle:
            // Extrudeur vide, ou une autre bobine à sortir : le T du fichier attend lui-même (StartHeat). Une bobine gardée
            // (F43) : la température d'abord, et le filament reculé revient ici (M109)
            if (const auto start = filament_memory::start_heat(preset_priority::nozzle_for_print(temps.nozzle), true); start.wait) {
                run("M109 S", start.target);
            }
            return;
        }
    }

} // namespace

void on_print_start() {
    replay = false;
    end_pending = false;
}

bool take_replay() {
    const bool r = replay;
    replay = false;
    return r;
}

} // namespace od3d::quick_start

/** \addtogroup G-Codes
 * @{
 */

/**
 *### M2030: OneDrop3D — départ rapide
 *
 * Du début des chauffes à l'attente avant la purge : remplace, dans le G-code de départ, tout ce qui va de M140 au M109
 * d'avant la purge. Le fichier garde M862.6 P"OD3D Depart", M555, G90, M83, G28 (avant), T et M109 S (après), et sa purge.
 *
 *#### Usage
 *
 *    M2030 B<plateau> S<buse> P<palpage> [C<chambre>]
 *
 *#### Parameters
 *
 * - `B` - température du plateau
 * - `S` - température d'impression de la buse (première couche)
 * - `P` - température de la buse pendant le palpage de la pièce (155 à S)
 * - `C` - température de la chambre ; absente : inchangée
 *
 * Une température manque ou dépasse la machine, ou la commande ne vient pas d'un fichier imprimé par l'imprimante (console,
 * port série : une pause ne pourrait pas la refaire) : message, puis arrêt de l'impression. Refusé aussi avec un stylo monté.
 * Arrêt : pris en compte pendant chaque étape. Pause : entre deux commandes, M2030 est refait à la reprise. « Passer »
 * pendant l'absorption, comme d'habitude. À la fin, la tête est à la place de la purge et la buse à S, ou encore en
 * chauffe si l'extrudeur est vide : le fichier met T puis M109 S.
 */
void PrusaGcodeSuite::M2030() {
    namespace qs = od3d::quick_start;
    std::optional<qs::Temps> temps;
    bool end_only = false; // N1, mis en file par M2030 lui-même : place de la purge et dernière chauffe, après la mesure du PA
    if (GCodeParser2 p; p.parse_marlin_command() && (queue.od3d_from_file() || (p.has_option('N') && qs::end_pending))) {
        end_only = p.has_option('N') && std::exchange(qs::end_pending, false);
        const auto chamber = p.option<int16_t>('C');
        if (!p.has_option('C') || chamber) {
            temps = qs::read(p.option<int16_t>('B'), p.option<int16_t>('S'), p.option<int16_t>('P'), chamber, BED_MAXTEMP - BED_MAXTEMP_SAFETY_MARGIN,
                Hotend::for_tool(PhysicalToolIndex::from_raw(0)).config().max_nozzle_temp - HEATER_MAXTEMP_SAFETY_MARGIN);
        }
    }
    if (!temps) {
        refuse_od3d(N_("Quick start refused: wrong temperatures, or not printed from a file."));
        return;
    }
    if (od3d::stylo::refuse_palpage()) {
        return; // avant toute chauffe
    }
    qs::on_print_start(); // refait après une pause ou un choc
    temps->probe = std::min(od3d::hand_temps::probe_for_print(temps->probe), temps->nozzle); // choisi à la main pendant le départ
    // Après une mesure automatique du PA, la buse garde sa température d'impression jusqu'à la fin du palpage
    const int16_t waiting = std::max<int16_t>(temps->probe, thermalManager.degTargetHotend(PhysicalToolIndex::from_raw(0)));
    qs::Run start { .temps = *temps };
    if (end_only) {
        for (const qs::Step step : { qs::Step::park, qs::Step::nozzle }) {
            if (!qs::goes_on()) {
                return;
            }
            start.step(step);
        }
        return;
    }
    for (const qs::Step step : qs::order(waiting)) {
        if (!qs::goes_on()) {
            return;
        }
        if (step == qs::Step::mesh && od3d::pa::auto_waiting()) {
            // La mesure du PA part au G29 A : elle passe après M2030 et déplace la tête, la fin de M2030 la suit donc
            char tail[40];
            snprintf(tail, sizeof(tail), "M2030 B%d S%d P%d N1", int(temps->bed), int(temps->nozzle), int(temps->probe));
            od3d::pa::set_auto_tail(tail);
        }
        start.step(step);
        if (step == qs::Step::mesh && od3d::pa::auto_started()) {
            qs::end_pending = true;
            return;
        }
    }
}

/** @}*/
