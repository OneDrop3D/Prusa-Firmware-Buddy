/// @file
#include "measure_session_od3d.hpp"
#include "filament_memory_od3d.hpp"
#include "force_probe_od3d.hpp"
#include "live_od3d.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <utility>

#include <common/marlin_server.hpp>
#include <common/marlin_vars.hpp>
#include <config_store/store_instance.hpp>
#include <filament.hpp>
#include <Marlin.h>
#include <feature/bedlevel/bedlevel.h>
#include <feature/pressure_advance/pressure_advance_config.hpp>
#include <feature/prusa/e-stall_detector.h>
#include <gcode/gcode.h>
#include <i18n.h>
#include <marlin_stubs/skippable_gcode.hpp>
#include <module/motion.h>
#include <module/planner.h>
#include <module/temperature.h>
#include <timing.h>
#include <tool/hotend/hotend.hpp>
#include <tool_index.hpp>
#include <feature/safety_timer/safety_timer.hpp>
#include <option/has_crash_detection.h>
#include <option/has_emergency_stop.h>
#if HAS_EMERGENCY_STOP()
    #include <feature/emergency_stop/emergency_stop.hpp>
#endif
#if HAS_CRASH_DETECTION()
    #include <feature/prusa/crash_recovery.hpp>
#endif

namespace od3d::session {

namespace {

    constexpr float default_smooth_time = 0.04f;
    float retract_mm = 0.8f; ///< contre le suintement, aux déplacements et à la fin (selon la matière, à chaque session)

    /// Série de l'assistant (voir measure_session_od3d.hpp)
    struct Series {
        bool active = false;
        bool (*cancelled)() = nullptr;
        bool full = false;
        bool mesh = false; ///< plateau entier palpé depuis series_begin()
        bool printed = false; ///< une purge au moins faite depuis series_begin() : plus de palpage du plateau entier
        pattern::Shelf shelf;
        std::optional<PurgeStart> purge; ///< ligne de purge réservée, pas encore imprimée
        int16_t bed_target = 0; ///< consigne du plateau suivie par step()
        std::optional<uint32_t> bed_since; ///< plateau à bed_target ±2 °C sans interruption depuis [ms]
    };
    Series series;

    constexpr float shelf_gap = 4.f; ///< entre deux motifs [mm]
    constexpr float purge_half = 3.f; ///< demi-largeur de la ligne de purge (cordon épais, comme la mesure automatique du PA)
    constexpr float keep_out_half = 8.f; ///< autour d'un point que la tête palpe encore pendant la série [mm]

    /// Drapeau d'arrêt de la session en cours (nullptr sans session)
    const std::atomic<bool> *active_stop = nullptr;

    // État d'avant la session (une seule à la fois, fil de Marlin)
    pressure_advance::Config saved_pa;
    user_planner_settings_t saved_settings;
    bool saved_stealth = false;
    Hotend::TargetTemperature saved_target = 0;
    int16_t saved_bed = 0;
    bool saved_leveling = false;
    bool z_homed = false; ///< origine Z refaite par home() dans cette session
    float retracted_by = 0.f; ///< filament reculé par la session [mm], remis par deretract()
    bool print_session = false; ///< mesure automatique au départ d'une impression (Session in_print)
    float left_retracted = 0.f; ///< recul laissé par la dernière session à sa fin [mm]
    std::optional<BlockEStallDetection> block_estall; ///< la détection de filament coincé lirait nos paliers comme des à-coups
    std::optional<SkippableGCode::Guard> skip_guard; ///< en impression : « Passer » sur l'écran Impression
#if HAS_CRASH_DETECTION()
    std::optional<Crash_Temporary_Deactivate> no_crash; ///< en impression : nos accélérations ne sont pas des collisions
#endif

    Hotend &hotend() {
        return Hotend::for_tool(PhysicalToolIndex::from_raw(0));
    }

    bool hot() {
        return !thermalManager.tooColdToExtrude(PhysicalToolIndex::from_raw(0));
    }

    /// Arrêt demandé, ou Marlin qui vide ses files (arrêt d'urgence, G29 abandonné)
    bool interrupted() {
        return planner.draining() || must_stop();
    }

    /// Mouvement mis en file comme G1 : maillage du plateau appliqué (to_machine_pos) et découpé. Le planificateur de Prusa
    /// prend la position de line_to_current_position telle quelle, sans le maillage : les lignes du motif étaient posées à
    /// une hauteur qui ne suivait pas le plateau (cordons trop hauts, « des fils » ; trouvé par la version dans le vide, e49fff00)
    ///
    /// Prusa découpe le mouvement (maillage tous les LEVELED_SEGMENT_LENGTH, arrêt d'urgence tous les 0,05 mm en Z et
    /// toutes les 0,1 s) : la descente de 15 mm de la purge en faisait ~300, et buffer_segment attendait ses places avec
    /// idle() au fond de la pile de la mesure (débordement de la pile de Marlin en 8.0.2.24, juste après la purge). Ici,
    /// des morceaux d'au plus `pieces` segments, chacun après une place pour lui seul : buffer_segment n'attend jamais.
    /// La file reste pleine entre les morceaux d'un même mouvement, comme un G1 de Prusa (jusqu'à la 8.0.2.27, chaque
    /// morceau attendait qu'elle retombe à queue_depth blocs : 4 blocs de 0,05 mm, 20 ms à 10 mm/s, vidés pendant un
    /// idle() : Z saccadé à la levée finale et à la descente de la purge, retour du 22/11)
    void queue_to(const xyze_pos_t &target, float speed) {
        constexpr float pieces = 8.f;
        static_assert(pieces + 2 < BLOCK_BUFFER_SIZE);
        const xyze_pos_t start = current_position;
        const xyze_pos_t diff = target - start;
        const float xy = std::hypot(diff.x, diff.y);
        float n = xy / (float(LEVELED_SEGMENT_LENGTH) * pieces);
#if HAS_EMERGENCY_STOP()
        n = std::max({ n, std::fabs(diff.z) / (buddy::EmergencyStop::max_segment_z_mm * pieces),
            speed > 0.f ? xy / speed / (buddy::EmergencyStop::max_segment_time_s * pieces) : 0.f });
#endif
        const int count = std::max(1, int(std::ceil(n)));
        for (int i = 1; i <= count; ++i) {
            // Même après un arrêt demandé (levée finale) : la file se vide d'elle-même ; vidée par Marlin, le mouvement est écarté
            while (planner.moves_free() <= uint8_t(pieces) && !planner.draining()) {
                idle(true);
            }
            destination = i == count ? target : start + diff * (float(i) / float(count));
            prepare_internal_move_to_destination(speed);
        }
    }
} // namespace

bool must_stop() {
    if ((active_stop && active_stop->load()) || series_cancelled() || planner.draining()) {
        return true;
    }
    if (skip_guard) {
        return skip_guard->is_skip_requested() || marlin_vars().print_state.get() != marlin_server::State::Printing;
    }
    return marlin_server::is_printing() || !marlin_server::printer_idle();
}

bool wait_ms(uint32_t ms) {
    const uint32_t start = ticks_ms();
    while (ticks_ms() - start < ms) {
        if (must_stop()) {
            return false;
        }
        idle(true);
    }
    return true;
}

bool wait_moves() {
    while (planner.processing()) {
        if (must_stop()) {
            return false;
        }
        idle(true);
    }
    return !must_stop();
}

bool wait_queue(uint8_t depth) {
    while (planner.movesplanned() >= depth) {
        if (must_stop()) {
            return false;
        }
        idle(true);
    }
    return !must_stop();
}

pattern::Rect printable_zone() {
    const pattern::Rect r {
        std::max(0.f, float(soft_endstop.min.x)),
        std::max(0.f, float(soft_endstop.min.y)),
        std::min(float(X_BED_SIZE), float(soft_endstop.max.x)),
        std::min(float(Y_BED_SIZE), float(soft_endstop.max.y)),
    };
    return r.grown(-edge_margin, -edge_margin);
}

// ---- Série de l'assistant ----

void series_begin(bool (*cancelled)()) {
    series = {};
    series.active = true;
    series.cancelled = cancelled;
    // La tête palpe encore ces points pendant la série : origine Z si elle se perd (G28), centre du plateau (dilatation
    // de la buse, M2003, si elle passe à la fin de la série)
    const pattern::Rect keep_out[] {
        pattern::Rect { Z_SAFE_HOMING_X_POINT, Z_SAFE_HOMING_Y_POINT, Z_SAFE_HOMING_X_POINT, Z_SAFE_HOMING_Y_POINT }.grown(keep_out_half, keep_out_half),
        pattern::Rect { X_BED_SIZE / 2.f, Y_BED_SIZE / 2.f, X_BED_SIZE / 2.f, Y_BED_SIZE / 2.f }.grown(keep_out_half, keep_out_half),
    };
    series.shelf = pattern::Shelf(printable_zone(), keep_out, shelf_gap);
}

void series_end() {
    series = {};
}

bool in_series() {
    return series.active;
}

bool series_cancelled() {
    return series.active && series.cancelled();
}

bool series_full() {
    return series.full;
}

std::optional<pattern::Rect> claim(float w, float h) {
    if (!series.active) {
        return std::nullopt;
    }
    const auto r = series.shelf.place(w, h);
    series.full = series.full || !r;
    return r;
}

std::optional<PurgeStart> purge_start() {
    if (!series.active) {
        return PurgeStart { purge_x, purge_y, -1.f };
    }
    if (!series.purge) {
        // Vers +X (comme la mesure automatique du PA) : la purge, essuyage compris, tient dans purge_length
        if (const auto r = claim(purge_length + 2.f, 2.f * purge_half)) {
            series.purge = PurgeStart { r->x0 + 1.f, r->y0 + purge_half, 1.f };
        }
    }
    return series.purge;
}

namespace {
    std::optional<LoadSpot> pending_spot; ///< set_load_spot(), fil de Marlin
}

std::optional<LoadSpot> take_load_spot() {
    if (series.active) {
        return series.purge ? std::optional(LoadSpot { series.purge->x, series.purge->y, purge_z }) : std::nullopt;
    }
    return std::exchange(pending_spot, std::nullopt);
}

void set_load_spot(std::optional<LoadSpot> spot) {
    pending_spot = spot;
}

bool mesh_ready() {
    return series.active && series.mesh && !axes_need_homing();
}

void step() {
    if (!series.active) {
        return;
    }
    const int16_t target = thermalManager.degTargetBed();
    const bool inside = target > 0 && std::fabs(thermalManager.degBed() - float(target)) <= 2.f; // la bande de heat_bed()
    if (!inside || target != series.bed_target) {
        series.bed_target = target;
        series.bed_since.reset();
    }
    if (inside && !series.bed_since) {
        series.bed_since = ticks_ms();
    }
}

uint32_t bed_steady_ms() {
    const bool steady = series.active && series.bed_since && thermalManager.degTargetBed() == series.bed_target;
    return steady ? ticks_ms() - *series.bed_since : 0;
}

Session::Session(const std::atomic<bool> &stop_requested, bool in_print) {
    active_stop = &stop_requested;
    planner.synchronize();
    if (in_print) {
        skip_guard.emplace();
#if HAS_CRASH_DETECTION()
        no_crash.emplace(); // file vide : Prusa ne change cet état qu'à l'arrêt
#endif
    }
    saved_pa = pressure_advance::get_axis_e_config();
    saved_settings = planner.user_settings;
    // Accélération max du filament de Prusa le temps de la mesure (F4 à F6 sont réglées avec elle, pas avec celle de
    // M2000) ; remise avec les réglages à la fin. Pendant la session, e_jump::refresh() n'y touche pas (suspended).
    if (saved_settings.max_filament_acceleration_mm_per_s2 != DEFAULT_MAX_FILAMENT_ACCELERATION) {
        auto s = saved_settings;
        s.max_filament_acceleration_mm_per_s2 = DEFAULT_MAX_FILAMENT_ACCELERATION;
        planner.apply_settings(s);
    }
    saved_stealth = config_store().stealth_mode.get();
    saved_target = hotend().nozzle_target_temp();
    saved_bed = thermalManager.degTargetBed();
    saved_leveling = planner.leveling_active;
    z_homed = false;
    retracted_by = 0.f;
    print_session = in_print;
    const auto tool = VirtualToolIndex::currently_selected_opt();
    retract_mm = pattern::retract_mm(tool && FilamentType::for_tool(*tool).parameters().is_flexible);
    block_estall.emplace();
    session_open = true;
}

Session::~Session() {
    if (!planner.draining()) {
        // Un peu de filament en arrière contre le suintement, buse levée au-dessus du motif
        retract();
        if (!axes_need_homing()) {
            xyze_pos_t target = current_position;
            target.z = std::min(current_position.z + end_lift, float(soft_endstop.max.z));
            queue_to(target, travel_speed_z);
        }
        planner.synchronize();
    }
    left_retracted = retracted_by;
    if (!planner.draining()) {
        pressure_advance::set_axis_e_config(saved_pa);
        if (planner.leveling_active != saved_leveling) {
            set_bed_leveling_enabled(saved_leveling);
        }
    }
    planner.apply_settings(saved_settings);
    planner.set_stealth_mode(saved_stealth);
    // Série : plateau gardé chaud, et la buse aussi avec une bobine dedans ; le test suivant va directement à sa
    // température (retour du 23/11 : la buse redescendait entre deux tests). Buse vide (dilatation, finie à 260 °C) :
    // consigne d'avant. La série coupe tout à sa fin. Mesure automatique au départ d'une impression : la buse reste chaude
    // pour le G-code de départ (retour du 25/11 : « après avoir calibré il redescend en température pour ensuite
    // remonter » ; sans chargement avant la mesure, la consigne d'avant était 0)
    if (!print_session && (!series.active || !filament_memory::loaded_slot())) {
        hotend().set_nozzle_target_temp(saved_target);
    }
    if (!series.active) {
        thermalManager.setTargetBed(saved_bed); // plateau laissé à sa consigne d'avant
    }
    block_estall.reset();
    session_open = false;
#if HAS_CRASH_DETECTION()
    no_crash.reset(); // après planner.synchronize() (ou l'arrêt de Marlin)
#endif
    skip_guard.reset();
    active_stop = nullptr;
    force_probe::release(); // la trace de la cellule (6 Ko) retourne au tas
}

float Session::smooth_time() const {
    return saved_pa.smooth_time > 0.f ? saved_pa.smooth_time : default_smooth_time;
}

Result Session::heat_bed(int16_t bed, int16_t nozzle_probe) {
    hotend().set_nozzle_target_temp(nozzle_probe); // la buse va à sa température de palpage pendant ce temps
    thermalManager.setTargetBed(bed);
    if (bed <= 0) {
        return Result::ok; // CAL-5 : matière sans plateau chauffé, rien à attendre (sinon 12 min puis échec)
    }
    // Encore chaud de l'impression d'avant (ASA à 110 °C, mesure à 60) : enceinte fermée, il redescend bien moins vite (audit du 25/12, B5)
    const bool cooling = thermalManager.degBed() > float(bed) + 2.f;
    buddy::SafetyTimerBlocker keep_heating; // comme M190 : au bout de 30 min, Prusa coupait la buse avec une alerte
    const uint32_t start = ticks_ms();
    std::optional<uint32_t> inside_since;
    while (true) {
        if (must_stop()) {
            return Result::stopped;
        }
        // La consigne réelle (Prusa peut la borner) ; une consigne retirée entre-temps : échec
        const int16_t target = thermalManager.degTargetBed();
        if (target < bed - 5) {
            return Result::heating;
        }
        const bool inside = std::fabs(thermalManager.degBed() - float(target)) <= 2.f;
        live::set(cooling ? N_("Bed cooling to %d\xC2\xB0"
                               "C: %d\xC2\xB0"
                               "C")
                          : N_("Bed heating to %d\xC2\xB0"
                               "C: %d\xC2\xB0"
                               "C"),
            target, int(std::lround(thermalManager.degBed())));
        const uint32_t now = ticks_ms();
        if (!inside) {
            inside_since.reset();
        } else if (!inside_since) {
            inside_since = now;
        } else if (now - *inside_since >= 2000) {
            return Result::ok;
        }
        if (now - start > (cooling ? 4 : 1) * bed_timeout_ms) {
            return Result::heating;
        }
        idle(true);
    }
}

Result Session::home(int16_t nozzle_probe) {
    // Buse chaude mais sous la température d'impression : pas de suintement pendant le palpage (Prusa : M109 R170
    // avant G28, le plateau chauffe pendant ce temps)
    if (const Result r = heat(nozzle_probe, 3.f, 1000, heat_timeout_ms, false); r != Result::ok) {
        return r;
    }
    // Origine Z toujours refaite (une fois par session), comme le G28 du G-code de départ de PrusaSlicer, plaque
    // vérifiée comme lui ; X et Y seulement s'il le faut. G28 O garderait une origine fausse que Prusa tient pour
    // bonne : prise sur un objet posé sur le plateau, la buse restait au-dessus du plateau pendant toute la mesure
    // (retour du 24/11 : PA « en l'air »)
    if (!z_homed || axes_need_homing()) {
        live::set(N_("Homing"));
        G28Flags flags { .precise = false };
#if HAS_PRINT_SHEET_DETECTION()
        flags.check_sheet = true;
#endif
        z_homed = GcodeSuite::G28_no_parser(false, false, true, flags);
    }
    if (interrupted()) {
        return Result::stopped;
    }
    return axes_need_homing() ? Result::homing : Result::ok;
}

Result Session::level(const pattern::Rect &area, int16_t nozzle_probe) {
    // Série : maillage du plateau entier repris (retour du 23/11 : « il fait plusieurs fois le palpage du plateau ») ;
    // origine là : ni attente de la buse, ni mouvement
    if (mesh_ready()) {
        set_bed_leveling_enabled(true);
        if (planner.leveling_active) {
            return Result::ok;
        }
    }
    if (const Result r = home(nozzle_probe); r != Result::ok) {
        return r;
    }
    // Origine refaite (perdue) : le maillage de la série reste
    if (series.active && series.mesh) {
        set_bed_leveling_enabled(true);
        return planner.leveling_active ? Result::ok : Result::leveling;
    }
    // Série, rien encore imprimé : le plateau entier, une fois pour toute la série
    const bool whole = series.active && !series.printed;

    // Comme le G-code de départ de PrusaSlicer pour la CORE One : moteur E coupé, nettoyage de la buse par
    // tapotements sur la bande avant droite, palpage de la zone imprimée (agrandie d'un point majeur de la grille,
    // comme Prusa le fait de la zone déclarée par M555), puis près de la purge, interpolation, extrapolation, maillage
    // activé
    GcodeSuite::process_subcommands_now_P("M84 E");
    live::set(N_("Nozzle cleaning on the front strip"));
    GcodeSuite::process_subcommands_now_P("G29 P9 X208 Y-2.5 W32 H4");
    if (interrupted() || ubl.g29_nozzle_cleaning_aborted) {
        return Result::stopped; // CALIB-1 : « Abandonner » : ni palpage ni motif avec la buse sale ; « Ignorer » continue
    }
    const pattern::Rect bed { 0.f, 0.f, float(X_BED_SIZE), float(Y_BED_SIZE) };
    const pattern::Rect probe = pattern::probe_rect(whole ? printable_zone() : area, MESH_X_DIST * GRID_MAJOR_STEP, MESH_Y_DIST * GRID_MAJOR_STEP, bed);
    if (probe.empty()) {
        return Result::no_room;
    }
    // Peut reprendre le maillage gardé d'une impression (F44, « Réutiliser le maillage ») : 4 points de contrôle seulement
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "G29 P1 X%.1f Y%.1f W%.1f H%.1f", double(probe.x0), double(probe.y0), double(probe.width()), double(probe.height()));
    live::set(N_("Probing the bed under the test lines"));
    GcodeSuite::process_subcommands_now(cmd);
    if (interrupted()) {
        return Result::stopped;
    }
    if (ubl.g29_probing_failed) {
        return Result::leveling;
    }
    GcodeSuite::process_subcommands_now_P("G29 P1 X150 Y0 W100 H20 C");
    if (interrupted()) {
        return Result::stopped;
    }
    if (ubl.g29_probing_failed) {
        return Result::leveling;
    }
    GcodeSuite::process_subcommands_now_P("G29 P3.2");
    GcodeSuite::process_subcommands_now_P("G29 P3.13");
    GcodeSuite::process_subcommands_now_P("G29 A");
    if (interrupted()) {
        return Result::stopped;
    }
    series.mesh = whole && planner.leveling_active;
    return planner.leveling_active ? Result::ok : Result::leveling;
}

Result Session::heat(int16_t temperature, float tolerance, uint32_t hold_ms, uint32_t timeout_ms, bool extrude) {
    Hotend &h = hotend();
    h.set_nozzle_target_temp(temperature);
    const uint32_t start = ticks_ms();
    std::optional<uint32_t> inside_since;
    while (true) {
        if (must_stop()) {
            return Result::stopped;
        }
        // La consigne réelle (Prusa peut la borner) ; une consigne retirée entre-temps (refroidissement) : échec
        const Hotend::TargetTemperature target = h.nozzle_target_temp();
        if (extrude ? target < EXTRUDE_MINTEMP : target < temperature - 20) {
            return Result::heating;
        }
        const float current = h.nozzle_temp().value_or(0.f);
        const bool inside = std::fabs(current - float(target)) <= tolerance;
        const uint32_t now = ticks_ms();
        if (!inside) {
            inside_since.reset();
        } else if (!inside_since) {
            inside_since = now;
        } else if (now - *inside_since >= hold_ms) {
            break;
        }
        if (inside && hold_ms >= 5000) { // attente de stabilité : le compte à rebours
            live::set(N_("Nozzle at %d\xC2\xB0"
                         "C, steady in %d s"),
                target, int((hold_ms - (now - inside_since.value_or(now)) + 999) / 1000));
        } else {
            live::set(current > float(target) ? N_("Nozzle cooling to %d\xC2\xB0"
                                                   "C: %d\xC2\xB0"
                                                   "C")
                                              : N_("Nozzle heating to %d\xC2\xB0"
                                                   "C: %d\xC2\xB0"
                                                   "C"),
                target, int(std::lround(current)));
        }
        if (now - start > timeout_ms) {
            return Result::heating;
        }
        idle(true);
    }
    return extrude && !hot() ? Result::heating : Result::ok;
}

Result Session::go_to_purge(float x, float y, float dir, bool along_y) {
    const float x_end = along_y ? x : x + dir * purge_length;
    const float y_end = along_y ? y + dir * purge_length : y;
    if (std::max(x, x_end) > soft_endstop.max.x || std::min(x, x_end) < soft_endstop.min.x || std::max(y, y_end) > soft_endstop.max.y
        || std::min(y, y_end) < soft_endstop.min.y) {
        return Result::no_room;
    }
    // Mesure automatique au départ d'une impression (retour du 25/11 : « une purge sur le plateau », « après il n'y a pas
    // de rétraction donc ça suinte ») : filament reculé comme Prusa à la pause avant le trajet et l'attente de la chauffe,
    // buse basse au-dessus du départ : la purge se pose sur le plateau dès son début. Sinon (chargement de la série posé au
    // départ de la purge) : purge de PrusaSlicer, depuis purge_z
    const float z = print_session ? purge_hover : purge_z;
    if (print_session) {
        // Après le palpage à 170 °C, la buse est juste à la limite d'extrusion de Prusa : quelques secondes de montée
        // (consigne déjà posée) avant de pouvoir reculer
        for (uint32_t waited = 0; !hot() && waited < 60'000; waited += 100) {
            if (!wait_ms(100)) {
                return Result::stopped;
            }
        }
        park_retract();
    }
    if (current_position.z < z) {
        do_blocking_move_to_z(z, travel_speed_z);
    }
    do_blocking_move_to_xy(x, y, travel_speed_xy);
    if (current_position.z > z) {
        do_blocking_move_to_z(z, travel_speed_z);
    }
    return must_stop() ? Result::stopped : Result::ok;
}

bool Session::purge(float x, float dir, bool along_y) {
    live::set(N_("Purge line"));
    deretract();
    // Depuis X249 : G0 E5 X235 Z0.2 F500, X225 E4 F500, X215 E4 F650, X205 E4 F800, puis essuyage X202 Z0.05 et
    // X199 Z0.2 à F8000 ; ici, les mêmes tronçons depuis x dans le sens dir
    struct Segment {
        float dx, z, e, feedrate_mm_min;
    };
    constexpr Segment segments[] = {
        { 14.f, 0.2f, 5.f, 500.f },
        { 24.f, 0.2f, 4.f, 500.f },
        { 34.f, 0.2f, 4.f, 650.f },
        { 44.f, 0.2f, 4.f, 800.f },
        { 47.f, 0.05f, 0.f, 8000.f },
        { purge_length, 0.2f, 0.f, 8000.f },
    };
    // Mesure automatique : la buse descend à la hauteur du cordon avant d'extruder, tout le cordon est posé en mouvement
    if (print_session && !move_z(segments[0].z)) {
        return false;
    }
    for (const Segment &s : segments) {
        if (must_stop()) { // pas d'attente de la file entre deux tronçons : elle se viderait (à-coups)
            return false;
        }
        xyze_pos_t target = current_position;
        (along_y ? target.y : target.x) = x + dir * s.dx;
        target.z = s.z;
        target.e += s.e;
        queue_to(target, s.feedrate_mm_min / 60.f);
    }
    if (!wait_moves()) {
        return false;
    }
    if (series.active) {
        series.purge.reset(); // faite : la suivante aura sa place
        series.printed = true;
    }
    return true;
}

bool Session::travel_to(float x, float y, float z, bool lower) {
    if (must_stop()) {
        return false;
    }
    retract();
    if (current_position.z < z + hop) {
        do_blocking_move_to_z(z + hop, travel_speed_z);
    }
    do_blocking_move_to_xy(x, y, travel_speed_xy);
    if (lower) {
        do_blocking_move_to_z(z, travel_speed_z);
    }
    return !must_stop();
}

bool Session::move_z(float z) {
    if (must_stop()) {
        return false;
    }
    do_blocking_move_to_z(z, travel_speed_z);
    return !must_stop();
}

bool Session::print_to(float x, float y, float e_per_mm, float speed) {
    if (!wait_queue()) {
        return false;
    }
    deretract();
    const float d = std::hypot(x - current_position.x, y - current_position.y);
    xyze_pos_t target = current_position;
    target.x = x;
    target.y = y;
    target.e += d * e_per_mm;
    queue_to(target, speed);
    return true;
}

void Session::retract() {
    if (retracted_by > 0.f || !hot() || !(retract_mm > 0.f)) {
        return;
    }
    xyze_pos_t target = current_position;
    target.e -= retract_mm;
    queue_to(target, pattern::retract_speed);
    retracted_by = retract_mm;
}

void Session::park_retract() {
    constexpr float park = STANDARD_RETRACT_LENGTH;
    if (retracted_by >= park || !hot() || !(retract_mm > 0.f)) { // retract_mm à 0 : flexible, jamais reculé
        return;
    }
    xyze_pos_t target = current_position;
    target.e -= park - retracted_by;
    queue_to(target, pattern::retract_speed);
    retracted_by = park;
}

void Session::deretract() {
    if (!(retracted_by > 0.f)) {
        return;
    }
    xyze_pos_t target = current_position;
    target.e += retracted_by;
    queue_to(target, pattern::retract_speed);
    retracted_by = 0.f;
}

float left_retracted_mm() {
    return left_retracted;
}

} // namespace od3d::session
