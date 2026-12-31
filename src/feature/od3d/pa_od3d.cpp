/// @file
/// Méthode : inspirée de PrusaPATuner (CNC Kitchen, AGPL-3.0), réimplémentée d'après sa description, sur un motif
/// imprimé (voir pa_math_od3d.hpp).
#include "pa_od3d.hpp"
#include "e_jump_od3d.hpp"
#include "live_od3d.hpp"
#include "load_cancel_od3d.hpp"
#include "force_probe_od3d.hpp"
#include "measure_session_od3d.hpp"
#include "spool_calib_od3d.hpp"
#include "filament_memory_od3d.hpp"
#include "plate_od3d.hpp"
#include "preset_priority_od3d.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <tuple>
#include <utility>
#include <span>

#include <FreeRTOS.h>
#include <task.h>

#include <common/marlin_server.hpp>
#include <common/marlin_vars.hpp>
#include <config_store/store_instance.hpp>
#include <cstdlib>
#include <cstring>
#include <feature/auto_retract/auto_retract.hpp>
#include <feature/bedlevel/bedlevel.h>
#include <gcode/gcode.h>
#include <gcode/parser.h>
#include <feature/print_status_message/print_status_message_mgr.hpp>
#include <feature/prusa/e-stall_detector.h>
#include <feature/prusa/MMU2/mmu2_mk4.h>
#include <filament.hpp>
#include <gcode_info.hpp>
#include <i18n.h>
#include <memory>
#include <loadcell.hpp>
#include <mapi/feedrates/standard_feedrates.hpp>
#include <mapi/motion.hpp>
#include <Marlin.h>
#include <feature/pressure_advance/pressure_advance_config.hpp>
#include <metric.h>
#include <timing.h>
#include <module/motion.h>
#include <module/planner.h>
#include <module/temperature.h>
#include <async_job/async_job.hpp>
#include <raii/scope_guard.hpp>
#include <tool/hotend/hotend.hpp>
#include <tool_index.hpp>
#include <utils/string_builder.hpp>
#include <utils/variant_utils.hpp>
#include <feature/od3d/store_od3d.hpp>

METRIC_DEF(metric_od3d_pa, "od3d_pa", METRIC_VALUE_CUSTOM, 0, METRIC_DISABLED);

namespace od3d::pa {

// ---- Mémoire ----

uint8_t key_for_slot(uint8_t slot) {
    const FilamentType type = FilamentType::for_tool_heuristic(VirtualToolIndex::from_raw(slot));
    if (!type) {
        return 0; // matière inconnue : pas de clé (une mesure d'avant la clé attend d'être adoptée)
    }
    const PhysicalToolIndex tool = PhysicalToolIndex::from_raw(0);
    const auto nozzle_um = uint16_t(std::lround(std::clamp(config_store().get_nozzle_diameter(tool), 0.f, 5.f) * 1000.f));
    return make_key(nozzle_um, config_store().get_nozzle_is_high_flow(tool), type.parameters().name, od3d_store().od3d_nozzle_e3d.get());
}

Record record(uint8_t slot) {
    if (slot >= VirtualToolIndex::count) {
        return {};
    }
    Record r = od3d_store().od3d_pa.get(slot);
    const uint8_t key = key_for_slot(slot);
    if (adopt(r, key, r.has_k())) {
        od3d_store().od3d_pa.set(slot, r); // une seule fois : mesure d'avant la clé, gardée pour cette configuration
    }
    return if_key(r, key); // M-02 : autre buse ou autre matière : rien
}

bool measured(uint8_t slot) {
    return record(slot).has_k();
}

std::optional<float> k_for_slot(uint8_t slot) {
    const Record r = record(slot);
    if (!r.applies()) {
        return std::nullopt; // pas de K, ou trop peu sûr (M-10) : le PA du trancheur sert
    }
    return k_from_e4(r.k_e4);
}

void set_record(uint8_t slot, const Record &r) {
    if (slot >= VirtualToolIndex::count) {
        return;
    }
    Record stamped = r;
    stamped.key = key_for_slot(slot); // M-02 : valable pour la buse et la matière de maintenant
    if (od3d_store().od3d_pa.get(slot) != stamped) {
        od3d_store().od3d_pa.set(slot, stamped);
    }
}

bool stale(uint8_t slot) {
    return slot < VirtualToolIndex::count && !measured(slot) && od3d_store().od3d_pa.get(slot).has_k();
}

bool printer_wins() {
    return od3d_store().od3d_pa_printer_wins.get();
}

void set_printer_wins(bool set) {
    od3d_store().od3d_pa_printer_wins.set(set);
    if (!set) {
        set_auto_mode(AutoMode::off); // REG-1, audit du 22/12, n° 38 : « Bobine neuve » ne se ferait plus jamais, des deux écrans
    }
}

bool flexible(uint8_t slot) {
    return slot < VirtualToolIndex::count && FilamentType::for_tool_heuristic(VirtualToolIndex::from_raw(slot)).parameters().is_flexible;
}

bool needs_measure(uint8_t slot) {
    return printer_wins() && !measured(slot) && !flexible(slot); // un flexible n'est jamais mesuré (M-09)
}

// ---- Application ----

namespace {

    /// Dernière valeur demandée par le trancheur pendant l'impression (M572 / M900), appliquée ou non
    float slicer_requested = NAN;

    uint8_t told_far = 0; ///< IMP-101 : emplacements dont le K trop loin du trancheur a été dit pendant cette impression

    void tell(const char *msgid, int n, const char *k); // plus bas : la ligne d'état de l'écran Impression

    /// F43 : bobine dans la buse pour Prusa (retenue après un redémarrage), capteurs d'accord : ni chargement ni purge
    std::optional<uint8_t> loaded_slot() {
        return filament_memory::loaded_slot();
    }

    /// IMP-101 : le K mesuré de slot, s'il peut remplacer celui du trancheur (slicer ; NAN : pas encore demandé). Trop
    /// loin, l'un des deux est faux : rien (le K du trancheur reste), et la ligne d'état le dit une fois par impression
    /// (say faux : au changement d'outil, où slicer est encore celui de l'ancienne bobine — audit du 22/12, n° 105)
    std::optional<float> measured_instead_of(uint8_t slot, float slicer, bool say = true) {
        const auto k = k_for_slot(slot);
        if (!k || near_slicer(*k, slicer)) {
            return k;
        }
        if (say && !(told_far & (1u << slot))) {
            told_far = uint8_t(told_far | (1u << slot));
            char text[12];
            snprintf(text, sizeof(text), "%.4f", double(*k)); // audit du 22/12, n° 114 : 4 décimales partout
            tell(N_("Slot %d PA unsure (K = %s), slicer PA kept"), int(slot + 1), text);
        }
        return std::nullopt;
    }

    /// Comme M572_internal, sans passer par lui (il ignorerait la valeur) : files vidées avant le changement
    void apply(float k) {
        if (!std::isfinite(k) || k < 0.f || k > 1.f) {
            return;
        }
        const pressure_advance::Config &current = pressure_advance::get_axis_e_config();
        const pressure_advance::Config wanted { .pressure_advance = k, .smooth_time = current.smooth_time };
        if (current == wanted) {
            return;
        }
        planner.synchronize();
        if (!planner.draining()) {
            pressure_advance::set_axis_e_config(wanted);
        }
    }

} // namespace

static void forget_auto_plan(); ///< définies avec le plan, plus bas
static void drop_auto_plan();

void on_tool_change() {
    release_start_hold(); // T de départ sans M109 après la levée du verrou : le filament reculé revient avant la purge
    drop_auto_plan(); // déjà au premier T : ce fichier n'a pas palpé le plateau, ou pas comme PrusaSlicer
    e_jump::refresh(); // M2000 : F de l'emplacement (même K : set_axis_e_config ne serait pas appelé)
    if (!printer_wins()) {
        return;
    }
    const auto slot = loaded_slot();
    if (!slot) {
        return;
    }
    if (const auto k = measured_instead_of(*slot, marlin_server::is_printing() ? slicer_requested : NAN, false)) {
        apply(*k);
    } else if (marlin_server::is_printing() && std::isfinite(slicer_requested)) {
        apply(slicer_requested); // emplacement sans K : la valeur du trancheur, pas celle de l'emplacement précédent
    }
}

namespace {
    StartHold start_hold; ///< mesure automatique faite : la buse garde sa consigne jusqu'à la chauffe d'impression

    // Avec le G1 E-2 du G-code de départ, la rétraction de parking de Prusa
    static_assert(start_hold_retract_mm + 2.f == float(STANDARD_RETRACT_LENGTH));

    /// Le filament peut reculer : dans la buse, buse assez chaude, pas un flexible (comme l'auto-rétraction de Prusa), pas
    /// déjà reculé par elle (elle le remet au premier mouvement d'extrusion ; un recul de plus lui en ferait perdre la trace)
    [[gnu::noinline]] bool can_retract() {
        const auto slot = loaded_slot();
        return slot && !thermalManager.tooColdToExtrude(PhysicalToolIndex::from_raw(0)) && !flexible(*slot) && !buddy::auto_retract().will_deretract();
    }

    /// Filament reculé (mm < 0) ou remis aux vitesses de parking de Prusa, sa position logique inchangée (comme
    /// AutoRetract::maybe_deretract_to_nozzle) : le G-code de départ la retrouve telle quelle, en E relatif comme absolu
    [[gnu::noinline]] void hidden_e_move(float mm) {
        if (mm == 0.f || planner.draining()) {
            return;
        }
        planner.synchronize();
        const float e = current_position.e;
        const float e_planner = planner.get_axis_position_mm(E_AXIS_N(active_extruder));
        {
            BlockEStallDetection no_stall;
            using buddy::standard_feedrates::Extruder;
            mapi::extruder_move(mm, buddy::standard_feedrates::current_extruder(mm < 0.f ? Extruder::retract : Extruder::deretract));
            planner.synchronize();
        }
        current_position.e = e;
        planner.set_e_position_mm(e_planner);
    }
} // namespace

int16_t start_nozzle_target(int16_t requested) {
    if (!start_hold.active) {
        return requested;
    }
    if (!marlin_server::is_printing()) {
        start_hold = {}; // impression finie ou arrêtée : plus rien à garder ni à remettre
        return requested;
    }
    const int16_t current = int16_t(Hotend::for_tool(PhysicalToolIndex::from_raw(0)).nozzle_target_temp());
    const HoldStep step = start_hold_step(start_hold, requested, current, can_retract());
    hidden_e_move(step.e_mm);
    return step.target;
}

bool retract_for_start() {
    if (start_hold.retracted || (buddy::auto_retract().will_deretract() && buddy::auto_retract().retracted_distance().value_or(0.f) >= start_hold_retract_mm)) {
        return true; // will_deretract() seul est vrai dès 0,1 mm : pas assez contre le suintement
    }
    if (!can_retract()) {
        return false;
    }
    start_hold.retracted = true;
    hidden_e_move(-start_hold_retract_mm);
    return true;
}

bool start_retracted() {
    return start_hold.active || start_hold.retracted || start_hold.carry_mm != 0.f;
}

void release_start_hold() {
    if (!marlin_server::is_printing()) {
        start_hold = {}; // impression finie ou arrêtée : rien à remettre
        return;
    }
    hidden_e_move(start_hold_release(start_hold));
}

void on_print_start(bool from_file) {
    start_hold = {};
    forget_auto_plan(); // impression d'avant arrêtée pendant sa mesure automatique : auto_active() restait vrai
    // Pas de changement du PA ici (boucle du serveur : on ne vide pas les files) ; le T du début du G-code ou le
    // premier M572 posent le K de l'emplacement
    slicer_requested = NAN;
    told_far = 0;
    e_jump::refresh(); // M2000 : mesure faite ou effacée depuis (sans vider les files)
    // Mesure automatique avant le G-code de départ du fichier (file vide au départ : elle passe en premier, comme les
    // G-codes que Prusa y met pour un G-code mono-outil avec le MMU) ; elle décide elle-même s'il y a quelque chose à faire
    if (from_file && auto_mode() != AutoMode::off && !GCodeInfo::getInstance().is_od3d_stylo()) { // stylo : ni chauffe ni extrusion
        std::ignore = marlin_server::enqueue_gcode_try("M1994 A");
    }
}

std::optional<float> override_slicer_pa(float requested) {
    if (!marlin_server::is_printing()) {
        return std::nullopt; // hors impression (console, M572 à la main) : toujours appliqué
    }
    slicer_requested = requested;
    if (!printer_wins()) {
        return std::nullopt;
    }
    const auto slot = loaded_slot();
    return slot ? measured_instead_of(*slot, requested) : std::nullopt;
}

// ---- Mesure ----

namespace {

    std::atomic<bool> stop_requested = false;
    std::atomic<bool> running = false;
    std::atomic<uint16_t> runs = 0;

    std::atomic<Phase> st_phase = Phase::idle;
    std::atomic<Error> st_error = Error::none;
    std::atomic<uint8_t> st_slot = 0;
    std::atomic<uint8_t> st_step = 0;
    std::atomic<uint8_t> st_steps = 0;
    std::atomic<uint16_t> st_k = k_none;
    std::atomic<int16_t> st_temperature = 0;
    std::atomic<bool> st_csv = false;

    LastRun last;
    constexpr LastRun no_run {}; ///< copiée dans last : pas de temporaire de ~1 Ko sur la pile de Marlin

    std::atomic<bool> followup = false; ///< en un clic : M1994 J1 en file derrière le chargement de Prusa
    std::optional<std::pair<int16_t, int16_t>> before_load; ///< consignes buse et plateau d'avant ce chargement

    /// Suite de G-codes mise en file (une seule à la fois : lue dès que M1994 rend la main)
    char sequence[256];

    /// Met sequence en file avant tout le reste, par la file d'injection de Prusa (ses suites internes, M600 de
    /// l'écran...) : elle passe dès que la commande en cours rend la main, avant les lignes du fichier ; rien si vide
    bool inject_sequence() {
        return sequence[0] == '\0' || marlin_server::inject(GCodeLiteral { .gcode = ConstexprString::from_str_unsafe(sequence) });
    }

    /// Paramètre S de M701 pour la matière de l'emplacement, comme le menu « Charger dans la buse » de Prusa ; pendant
    /// l'impression, celle du fichier si l'imprimante ne la connaît pas (heuristique de Prusa, comme auto_type())
    const char *filament_param(uint8_t slot, std::span<char> out) {
        StringBuilder sb(out);
        FilamentType::for_tool_heuristic(VirtualToolIndex::from_raw(slot)).build_encoded_gcode_param(sb);
        return sb.str();
    }

    METRIC_DEF(metric_od3d_stack, "od3d_stack", METRIC_VALUE_INTEGER, 0, METRIC_DISABLED);

    /// Pile libre la plus basse de la tâche de Marlin depuis son démarrage [octets] : la marge réelle, relevée après la
    /// purge et après les lignes (les points les plus profonds de la mesure)
    uint32_t stack_free_min() {
        const uint32_t free = uint32_t(uxTaskGetStackHighWaterMark(nullptr)) * sizeof(StackType_t);
        metric_record_integer(&metric_od3d_stack, int(free));
        return free;
    }

    using session::must_stop;
    using session::wait_moves;
    using session::wait_ms;

    constexpr float accel_xy = 5000.f; ///< comme PrusaPATuner ; la limite d'accélération du filament de Prusa reste
    constexpr uint8_t min_confidence = 30; ///< en dessous, rien n'est enregistré (le choix à l'œil reste possible)
    constexpr float tick_speed = 10.f; ///< traits des repères [mm/s]

    void fail(Error e) {
        st_error = e;
        st_phase = e == Error::none ? Phase::done : Phase::failed;
    }

    /// Repères de la ligne index (grand motif seulement) : son numéro en traits vers l'arrière, à droite de la ligne, un
    /// sur cinq plus long. false s'il faut s'arrêter.
    bool print_marks(session::Session &session, const pattern::Lines &lines, uint8_t index, float e_mm, float z) {
        static std::array<pattern::Tick, max_lines> ticks; // hors de la pile de Marlin (une seule mesure à la fois)
        const size_t n = lines.marks > 0 ? pattern::tally(uint8_t(index + 1), ticks) : 0;
        const float y = lines.y(index);
        const float x_ticks = lines.x0 + lines.length + pattern::tick_gap;
        for (size_t i = 0; i < n; ++i) {
            // D'un trait au suivant : rétraction et levée (retour du 23/11 : « il n'y a pas de rétractation »)
            const float tx = x_ticks + ticks[i].dx;
            if (!session.travel_to(tx, y, z) || !session.print_to(tx, y + ticks[i].length, e_mm, tick_speed) || !wait_moves()) {
                return false;
            }
        }
        return true;
    }

    /// Une ligne du motif : PA = k, lancement lent puis cycles × (rapide, lent) le long de X, dans le sens de la ligne
    /// (lines.dir()), trace analysée (vitesse en valeur absolue : les deux sens se lisent pareil). Repères à droite :
    /// après une ligne vers +X, avant une ligne vers −X (la tête y est déjà). false s'il faut s'arrêter.
    bool measure_line(session::Session &session, float k, float smooth_time, const Params &params, const pattern::Lines &lines, uint8_t index, Waveform *wave,
        BlockResult &result, FILE *csv, ModelFit *model) {
        const Profile prof = profile(params);
        const float ls = prof.v_lo * params.slow_s, lf = prof.v_hi * params.fast_s;
        const float e_mm = pattern::e_per_mm(params.bead);
        const float z = params.bead.height;
        const float y = lines.y(index);
        const float dir = lines.dir(index);

        if (lines.reversed(index) && !print_marks(session, lines, index, e_mm, z)) {
            return false;
        }
        // Buse au départ de la ligne, posée à hauteur de couche (déplacement levé, rétraction), puis filament remis tête
        // arrêtée, comme le trancheur : la pression se rétablit avant l'enregistrement de la force (400 ms plus loin),
        // jamais pendant un créneau mesuré. Motif tourné : lines.at() donne le point du plateau
        if (const pattern::Point p = lines.at(lines.x_start(index), y); !session.travel_to(p.x, p.y, z)) {
            return false;
        }
        session.deretract();
        planner.synchronize();
        if (must_stop()) {
            return false;
        }
        pressure_advance::set_axis_e_config({ .pressure_advance = k, .smooth_time = smooth_time });

        // Cellule en haute précision (320 Hz, sans le canal du capteur de filament) le temps de la ligne seulement
        {
            Loadcell::HighPrecisionEnabler high_precision(loadcell);
            if (!wait_ms(250)) {
                return false;
            }
            // Vitesse lue le long des lignes ; l'extrudeur aussi pour ModelFit, si la ligne tient dans sa trace plus courte
            const bool with_e = model && block_duration_s(params) < 5.5f;
            force_probe::start(lines.along_y, with_e);
            ScopeGuard stop_probe = [] { force_probe::stop(); };
            if (!wait_ms(150)) { // tête arrêtée : zéro de la force
                return false;
            }
            float x = lines.x_start(index);
            const auto segment = [&](float length, float speed) {
                x += dir * length;
                const pattern::Point p = lines.at(x, y);
                return session.print_to(p.x, p.y, e_mm, speed);
            };
            if (!segment(ls, prof.v_lo)) {
                return false;
            }
            for (uint8_t c = 0; c < params.cycles; ++c) {
                if (!segment(lf, prof.v_hi) || !segment(ls, prof.v_lo)) {
                    return false;
                }
            }
            if (!wait_moves() || !wait_ms(150)) {
                return false;
            }
            force_probe::stop();
            result = analyse_block(force_probe::trace(), force_probe::dt(), prof, wave);
            if (with_e && !force_probe::overflowed() && result.valid()) {
                model->add(force_probe::trace(), force_probe::extrusion(), force_probe::dt(), prof, e_mm);
            }
        }

        if (!lines.reversed(index) && !print_marks(session, lines, index, e_mm, z)) {
            return false;
        }
        session.retract();
        if (csv) {
            // CAL-1 : la trace (12 à 30 Ko) s'écrit buse rétractée et levée, sinon une goutte au bout de la ligne ; elle
            // reste valable jusqu'au prochain force_probe::start()
            if (!session.move_z(z + session::hop)) {
                return false;
            }
            std::ignore = force_probe::write_csv(csv, k);
        }
        return true;
    }

    void record_result(FILE *csv, float k, const BlockResult &r) {
        metric_record_custom(&metric_od3d_pa, " k=%.4f,lag=%.5f,cost=%.5f,over=%.3f,under=%.3f,amp=%.2f,noise=%.3f,cyc=%ui",
            double(k), double(r.lag_s), double(r.cost), double(r.overshoot), double(r.undershoot), double(r.amplitude_g), double(r.noise), unsigned(r.cycles));
        if (csv) {
            force_probe::csv_printf(csv, "R,%.4f,%.5f,%.5f,%.3f,%.3f,%.2f,%.3f,%u\n", double(k), double(r.lag_s), double(r.cost), double(r.overshoot),
                double(r.undershoot), double(r.amplitude_g), double(r.noise), unsigned(r.cycles));
        }
    }

    /// 31/12 : une ligne par mesure dans /usb/OD3D_PA.CSV, la mesure automatique comprise : de vraies valeurs pour régler la
    /// méthode. Écrite à part (AsyncJob) : une clé lente ne retient pas la buse chaude sur la dernière ligne
    struct Journal {
        Choice choice;
        std::array<SweepPoint, LastRun::max_points> points;
        uint8_t count = 0;
        uint8_t slot = 0;
        AsyncJob writer;
    } journal; // hors de la pile ; lu par la tâche des travaux, réécrit seulement quand elle a fini

    void write_journal() {
        FILE *const file = fopen("/usb/OD3D_PA.CSV", "a");
        if (!file) {
            return;
        }
        ScopeGuard close = [&] { fclose(file); };
        const Choice &c = journal.choice;
        force_probe::csv_printf(file, "slot %u,k %.4f,confidence %u,fit %u,error %.4f,delay %.4f,k_lag %.4f,k_cost %.4f,rise %.4f,fall %.4f,slope %.2f", unsigned(journal.slot + 1), double(c.k),
            unsigned(c.confidence), unsigned(c.fit), double(c.error), double(c.delay), double(c.k_lag), double(c.k_cost), double(c.k_rise), double(c.k_fall), double(c.slope));
        for (size_t i = 0; i < journal.count; ++i) {
            const SweepPoint &p = journal.points[i];
            force_probe::csv_printf(file, ",%.4f:%.4f:%.0f:%.2f", double(p.k), double(p.r.lag_s), double(p.r.amplitude_g), double(p.r.noise));
        }
        force_probe::csv_printf(file, "\n");
    }

    void log_run(uint8_t slot, const Choice &choice, std::span<const SweepPoint> points) {
        if (!marlin_server::get_media_inserted() || journal.writer.is_active()) {
            return;
        }
        journal.choice = choice;
        journal.slot = slot;
        journal.count = uint8_t(std::min(points.size(), journal.points.size()));
        std::copy_n(points.begin(), journal.count, journal.points.begin());
        journal.writer.issue([](AsyncJobExecutionControl &) { write_journal(); });
    }

    Error error_of(session::Result r) {
        switch (r) {
        case session::Result::ok:
            return Error::none;
        case session::Result::stopped:
            return Error::stopped;
        case session::Result::homing:
            return Error::homing;
        case session::Result::no_room:
            return Error::no_room;
        case session::Result::heating:
            return Error::heating;
        case session::Result::leveling:
            return Error::leveling;
        }
        return Error::stopped;
    }

    Error error_of(Fit fit) {
        switch (fit) {
        case Fit::ok:
            return Error::none;
        case Fit::too_few_points:
            return Error::too_few_points;
        case Fit::weak_signal:
            return Error::weak_signal;
        case Fit::no_crossing:
            return Error::no_crossing;
        case Fit::out_of_range:
            return Error::out_of_range;
        }
        return Error::too_few_points;
    }

} // namespace

Status status() {
    return {
        .phase = st_phase.load(),
        .error = st_error.load(),
        .slot = st_slot.load(),
        .step = st_step.load(),
        .steps = st_steps.load(),
        .k_e4 = st_k.load(),
        .temperature = st_temperature.load(),
        .csv = st_csv.load(),
    };
}

bool is_running() {
    return running.load() || followup.load();
}

uint16_t run_count() {
    return runs.load();
}

void request_stop() {
    stop_requested = true; // aussi pour le M1994 J1 en file : il s'arrêtera aussitôt ; le chargement avant lui : gui_step()
}

const LastRun &last_run() {
    return last;
}

void clear(uint8_t slot) {
    set_record(slot, Record {});
    // CALIB-5, CALIB-6 : la dernière mesure de cet emplacement part avec lui (nouvelle bobine, « Effacer ») : ni ses
    // lignes au choix à l'œil (le K d'une autre matière), ni sa courbe, ni sa note
    if (!running && last.slot == slot) {
        last.slot = 0xff;
    }
    if (!running && st_slot == slot) {
        st_phase = Phase::idle;
    }
}

bool choose_line(uint8_t slot, uint8_t line) {
    if (running || last.slot != slot || line >= last.points || slot >= VirtualToolIndex::count) {
        return false;
    }
    const uint16_t e4 = k_to_e4(last.k[line]);
    if (e4 == k_none) {
        return false;
    }
    set_record(slot, { .k_e4 = e4, .confidence = 100, .source = Record::chosen });
    if (st_slot == slot) {
        st_phase = Phase::idle; // CALIB-6 : la note ne demande plus de choisir la ligne
    }
    return true;
}

namespace {

    /// Réglages des mouvements de la mesure (remis par la session) : pas de mode furtif, accélérations de PrusaPATuner
    void fast_moves(const Params &params) {
        planner.set_stealth_mode(false); // ses limites fausseraient les changements de vitesse
        auto s = planner.user_settings;
        for (const AxisEnum axis : { X_AXIS, Y_AXIS }) {
            s.max_acceleration_mm_per_s2[axis] = std::max<uint32_t>(s.max_acceleration_mm_per_s2[axis], uint32_t(accel_xy));
            s.max_feedrate_mm_s[axis] = std::max(s.max_feedrate_mm_s[axis], profile(params).v_hi * 1.2f);
        }
        s.acceleration = accel_xy;
        s.travel_acceleration = accel_xy;
        planner.apply_settings(s); // les limites matérielles de Prusa s'appliquent encore
    }

    /// Lignes d'un balayage de rq, de l'avant vers l'arrière depuis (x, y)
    pattern::Lines lines_for(const Request &rq, uint8_t count, float x, float y) {
        pattern::Lines lines;
        lines.x0 = x;
        lines.y0 = y;
        lines.pitch = rq.pitch;
        lines.length = line_length(rq.params);
        lines.marks = rq.compact ? 0.f : pattern::tally_width(count);
        lines.count = count;
        lines.bead = rq.params.bead;
        return lines;
    }

    /// Le MMU peut charger : présent, actif, pas en erreur
    bool mmu_ready() {
        using Code = decltype(MMU2::mmu2.MMUCurrentErrorCode());
        const Code code = MMU2::mmu2.MMUCurrentErrorCode();
        return MMU2::mmu2.Enabled() && (code == Code::OK || code == Code::RUNNING);
    }

    /// K de départ de la recherche (motif compact) : celui de l'emplacement, sinon celui d'un autre emplacement de la
    /// même matière, sinon default_prior
    float prior_k(uint8_t slot) {
        if (const auto k = k_for_slot(slot)) {
            return *k;
        }
        const FilamentType type = FilamentType::for_tool_heuristic(VirtualToolIndex::from_raw(slot));
        // Par le nom de la matière, comme key_for_slot() : un filament à couleur (ad hoc) porte le numéro de son
        // emplacement, deux ne sont jamais égaux (audit du 22/12, n° 86)
        const auto name = type.parameters().name;
        for (uint8_t other = 0; type && other < VirtualToolIndex::count; ++other) {
            if (other != slot
                && std::string_view(FilamentType::for_tool_heuristic(VirtualToolIndex::from_raw(other)).parameters().name) == std::string_view(name)) {
                if (const auto k = k_for_slot(other)) {
                    return *k;
                }
            }
        }
        return default_prior;
    }

    /// Grand motif : balayage grossier puis fin autour du premier choix, une ligne par K dans l'ordre ; motif compact :
    /// une ligne par K que demande next_k() (recherche adaptative). K enregistré s'il est sûr. Buse chaude et purgée,
    /// lignes placées.
    Error sweep(session::Session &session, const Request &rq, const pattern::Lines &lines, FILE *csv) {
        // Hors de la pile de Marlin (une seule mesure à la fois)
        static std::array<float, LastRun::max_points> ks;
        static std::array<SweepPoint, LastRun::max_points> points;
        static Waveform wave;
        static std::array<float, 8> fine;
        const float smooth_time = session.smooth_time();
        // 31/12 : modèle de la buse, au tas le temps des lignes ; pas la place : le K se lit comme avant (choose_k())
        ModelFit *const model = xPortGetFreeHeapSize() >= sizeof(ModelFit) + 8 * 1024 ? static_cast<ModelFit *>(malloc_fallible(sizeof(ModelFit))) : nullptr;
        if (model) {
            std::construct_at(model);
        }
        ScopeGuard free_model = [&] { free(model); };
        st_phase = Phase::measuring;
        st_steps = lines.count; // motif compact : au plus (la recherche s'arrête souvent avant)
        last = no_run;
        last.slot = rq.slot;
        last.compact = rq.compact;
        size_t n = 0;
        float best_cost = INFINITY;
        Error stop = Error::stopped; ///< raison d'un run_line() à false
        const auto run_line = [&](float k) -> bool {
            st_step = uint8_t(n + 1);
            st_k = k_to_e4(k);
            live::set(N_("Test line %d/%d, K = 0.%04d"), int(n + 1), int(lines.count), int(std::clamp<long>(std::lround(k * 10000.f), 0, 9999)));
            BlockResult r;
            if (!measure_line(session, k, smooth_time, rq.params, lines, uint8_t(n), &wave, r, csv, model)) {
                return false;
            }
            points[n] = { k, r };
            last.k[n] = k;
            last.lag[n] = r.lag_s;
            last.cost[n] = r.cost;
            ++n;
            last.points = uint8_t(n);
            record_result(csv, k, r);
            if (r.valid()) {
                if (r.cost < best_cost) {
                    best_cost = r.cost;
                    last.best = wave;
                    last.k_best = k;
                }
            }
            // Pas de force dès les premières lignes : la buse ne touche pas le plateau, on s'arrête (retour du 24/11)
            if (in_air(std::span(points.data(), n))) {
                stop = Error::no_force;
                return false;
            }
            return true;
        };
        Choice choice;
        if (rq.compact) {
            const Search search { .prior = prior_k(rq.slot), .k_min = rq.k_min, .k_max = rq.k_max, .step = rq.k_step, .cap = lines.count, .min_confidence = min_confidence };
            while (const auto k = next_k(std::span(points.data(), n), search, {}, model)) {
                if (!run_line(*k)) {
                    return stop;
                }
            }
            choice = choose_k(std::span(points.data(), n), rq.k_min, rq.k_max, rq.k_step, {}, model);
        } else {
            const size_t coarse = sweep_values(rq.k_min, rq.k_max, rq.k_step, std::span(ks.data(), ks.size() - 8));
            for (size_t i = 0; i < coarse; ++i) {
                if (!run_line(ks[i])) {
                    return stop;
                }
            }
            choice = choose_k(std::span(points.data(), n), rq.k_min, rq.k_max, rq.k_step, {}, model);
            if (choice.fit == Fit::ok && rq.refine > 0) {
                const size_t m = refine_values(choice.k, rq.k_step / 4.f, rq.refine, 0.f, 1.f, fine);
                st_steps = uint8_t(coarse + m);
                for (size_t i = 0; i < m && n < lines.count; ++i) {
                    if (!run_line(fine[i])) {
                        return stop;
                    }
                }
                choice = choose_k(std::span(points.data(), n), rq.k_min, rq.k_max, rq.k_step, {}, model);
            }
        }
        last.choice = choice;
        log_run(rq.slot, choice, std::span<const SweepPoint>(points.data(), n));
        const uint32_t stack_free = stack_free_min();
        if (csv) {
            force_probe::csv_printf(csv, "C,%.4f,%u,%u,%.3f,%.4f,%.4f\n", double(choice.k), unsigned(choice.confidence), unsigned(choice.fit), double(choice.slope),
                double(choice.k_lag), double(choice.k_cost));
            force_probe::csv_printf(csv, "# stack %u\n", unsigned(stack_free));
        }
        st_k = k_to_e4(choice.k);
        if (choice.fit != Fit::ok) {
            return error_of(choice.fit);
        }
        // 31/12 : une mesure « peu sûre » ne prend pas la place d'une bonne
        if (choice.confidence < min_confidence || (choice.confidence < apply_confidence && record(rq.slot).applies())) {
            return Error::low_confidence;
        }
        set_record(rq.slot, { .k_e4 = k_to_e4(choice.k), .confidence = choice.confidence, .source = Record::measured });
        return Error::none;
    }

    /// Une mesure commence : état remis à zéro pour l'emplacement
    void begin(uint8_t slot) {
        st_slot = slot;
        st_step = 0;
        st_steps = 0;
        st_k = k_none;
        st_csv = false;
        st_error = Error::none;
        st_phase = Phase::preparing;
    }

    struct Temperatures {
        int16_t nozzle; ///< impression
        int16_t bed;
        int16_t probe; ///< buse pendant le palpage
    };

    /// Consignes de la mesure, celles de la matière par défaut ; bornées (les maximums de Prusa s'appliquent encore).
    /// Palpage à la température de palpage de PrusaSlicer, la plus chaude sans suintement (F44) : la buse ne chauffe
    /// pas davantage pendant le palpage (goutte sous la buse, dilatation comptée à la consigne), elle monte juste après.
    Temperatures temperatures_for(const FilamentTypeParameters &material, int16_t nozzle, int16_t bed) {
        const int16_t t = std::clamp<int16_t>(nozzle > 0 ? nozzle : material.nozzle_temperature, EXTRUDE_MINTEMP + 10, session::max_temperature);
        // G-code de départ de PrusaSlicer pour la CORE One : M109 R175 pour les PET, la table de Prusa (170) les met à 170
        const int16_t probe = material.nozzle_preheat_temperature + (strstr(material.name.data(), "PET") && material.nozzle_preheat_temperature == 170 ? 5 : 0);
        return {
            .nozzle = t,
            .bed = plate::for_measure(std::clamp<int16_t>(bed > 0 ? bed : material.heatbed_temperature, 0, session::max_bed_temperature), material.name.data()), // IMP-102
            .probe = std::min<int16_t>(probe, t),
        };
    }

    // Départ rapide (F4-b) : la purge commence pendant la montée de la buse, les lignes attendent une température stable
    // (K dépend de la viscosité : mesurer pendant la montée le fausserait).
    // Purge à purge_below °C de la consigne : presque à la température des lignes (20 °C jusqu'à la 8.0.2.27 : PETG
    // purgé à 223 °C pour des lignes à 230 °C, retour du 22/11) ; quelques secondes de plus seulement
    constexpr float purge_below = 5.f;
    constexpr float stable_tolerance = 1.5f; ///< [°C]
    constexpr uint32_t stable_ms = 5000;

    /// Plateau et buse (température de palpage) chauffent ensemble ; origine dès la buse à sa température de palpage,
    /// pendant que le plateau chauffe ; nettoyage de la buse et palpage de area une fois le plateau chaud. Comme le G-code
    /// de départ de la CORE One (M140, M109 R170, G28, M190, G29 P9, G29 P1), sans la redescente de la buse à 100 °C.
    Error prepare_bed(session::Session &session, const pattern::Rect &area, const Temperatures &t) {
        thermalManager.setTargetBed(t.bed);
        st_phase = Phase::bed;
        // Série de l'assistant, maillage repris : ni origine ni palpage ; la buse chauffe pendant l'attente du plateau et
        // le déplacement vers la purge (heat_and_purge)
        const bool reuse = session::mesh_ready();
        session::Result r = reuse ? session::Result::ok : session.heat(t.probe, 3.f, 1000, session::heat_timeout_ms, false);
        if (r == session::Result::ok && !reuse) {
            st_phase = Phase::preparing;
            r = session.home(t.probe);
        }
        if (r == session::Result::ok) {
            st_phase = Phase::bed;
            r = session.heat_bed(t.bed, t.probe);
        }
        if (r == session::Result::ok) {
            st_phase = Phase::leveling;
            r = session.level(area, t.probe);
        }
        return error_of(r);
    }

    /// Buse à sa consigne : au-dessus du départ de la purge pendant la montée, purge dès purge_below °C sous la
    /// consigne, puis attente d'une température stable avant les lignes ; along_y : purge le long de Y
    Error heat_and_purge(session::Session &session, int16_t nozzle, float x, float y, float dir, bool along_y = false) {
        st_phase = Phase::heating;
        Hotend::for_tool(PhysicalToolIndex::from_raw(0)).set_nozzle_target_temp(nozzle); // la montée commence pendant le déplacement
        if (const session::Result r = session.go_to_purge(x, y, dir, along_y); r != session::Result::ok) {
            return error_of(r);
        }
        // Jamais sous la limite d'extrusion à froid de Prusa (consigne bornée à EXTRUDE_MINTEMP + 10 au moins)
        const float purge_tolerance = std::min(purge_below, float(nozzle - EXTRUDE_MINTEMP - 5));
        if (const session::Result r = session.heat(nozzle, purge_tolerance, 0); r != session::Result::ok) {
            return error_of(r);
        }
        st_phase = Phase::priming;
        if (!session.purge(along_y ? y : x, dir, along_y)) {
            return Error::stopped;
        }
        // Buse levée, filament rétracté pendant l'attente : pas de goutte au bout de la purge
        session.retract();
        if (!session.move_z(session::hop)) {
            return Error::stopped;
        }
        st_phase = Phase::heating;
        return error_of(session.heat(nozzle, stable_tolerance, stable_ms));
    }

} // namespace

void calibrate(const Request &rq, bool load_tried) {
    followup = false;
    // Arrêt effacé à la fin, pas au départ (ECR-6) : un « Annuler » pendant que M1994 attend en file vaut pour cette
    // mesure ; gardé pour la suite J1 en file derrière le chargement. Après l'état : l'interface lit l'état une fois
    // runs changé
    ScopeGuard count_run = [] {
        if (!followup) {
            stop_requested = false;
        }
        ++runs;
    };
    begin(rq.slot);
    if (load_tried && before_load) {
        // Consignes remises comme avant le chargement de Prusa (il laisse la buse chaude) : la session les remettra à la fin
        Hotend::for_tool(PhysicalToolIndex::from_raw(0)).set_nozzle_target_temp(before_load->first);
        thermalManager.setTargetBed(before_load->second);
        before_load.reset();
    }

    if (marlin_server::is_printing() || !marlin_server::printer_idle()) {
        fail(Error::printing);
        return;
    }
    static std::array<float, LastRun::max_points> ks; // hors de la pile de Marlin
    const size_t coarse = sweep_values(rq.k_min, rq.k_max, rq.k_step, std::span(ks.data(), ks.size() - 8));
    if (rq.slot >= VirtualToolIndex::count || !is_valid(rq.params) || coarse < 3 || coarse + rq.refine > max_lines || rq.k_min < 0.f || rq.k_max > 1.f
        || rq.refine > 8 || !(rq.pitch >= 2.f && rq.pitch <= 20.f) || !std::isfinite(rq.x) || !std::isfinite(rq.y)) {
        fail(Error::bad_request);
        return;
    }
    const FilamentType type = FilamentType::for_tool(VirtualToolIndex::from_raw(rq.slot));
    if (!type) {
        fail(Error::not_loaded); // matière inconnue : rien à charger ni à chauffer
        return;
    }
    // En un clic : la bobine est chargée par le MMU si elle n'est pas dans la buse ; jamais avec un MMU en erreur
    const bool in_nozzle = loaded_slot() == rq.slot;
    if (stop_requested || session::series_cancelled()) {
        fail(Error::stopped); // annulé en file ou pendant le chargement : rien n'est chargé ni chauffé
        return;
    }
    if (!in_nozzle && load_tried) {
        fail(Error::load_failed); // chargement déjà tenté : pas de seconde tentative
        return;
    }
    // MMU activé qui ne répond pas (à flasher, M709 S2) : rien n'est sûr dans la buse, jamais de motif dans le vide
    if (config_store().mmu2_enabled.get() && !mmu_ready()) {
        fail(Error::mmu);
        return;
    }
    // Pas dans la buse : chargement de Prusa mis en file, avec le MMU ou, sans MMU, sa demande d'insérer le filament
    // (« Arrêter » y passe la mesure : load_failed au retour)
    const FilamentTypeParameters material = type.parameters();
    if (material.is_flexible) {
        fail(Error::flexible); // M-09 : les débits fixes de la mesure (jusqu'à 10 mm³/s) pousseraient trop un TPU
        return;
    }
    Temperatures t = temperatures_for(material, rq.temperature, rq.bed_temperature);
    st_temperature = t.nozzle;

    // Motif : une ligne par K, de l'avant vers l'arrière (grand : grossier + fin, repères à droite ; compact : place
    // pour compact_cap lignes) ; il doit tenir dans la zone imprimable (bords du plateau et course)
    pattern::Lines lines = lines_for(rq, rq.compact ? compact_cap : uint8_t(coarse + rq.refine), rq.x, rq.y);
    if (!session::printable_zone().contains(lines.area())) {
        fail(Error::no_room);
        return;
    }

    if (!in_nozzle) {
        // Jamais le MMU depuis cette pile (débordement en 8.0.2.23) : « Charger dans la buse » de Prusa mis en file,
        // puis cette mesure avec J1 ; M1994 rend la main. Le plateau chauffe pendant le chargement (F4-b).
        char filament[16];
        if (!oneclick_sequence(sequence, rq, filament_param(rq.slot, filament), t.bed) || !inject_sequence()) {
            fail(Error::mmu);
            return;
        }
        before_load.emplace(Hotend::for_tool(PhysicalToolIndex::from_raw(0)).nozzle_target_temp(), thermalManager.degTargetBed());
        st_phase = Phase::loading;
        live::set(N_("Loading slot %d into the nozzle"), rq.slot + 1);
        followup = true; // « en cours » pour l'interface jusqu'à la suite
        return;
    }

    // Retour du 16/12 (« après le PA, il ne décharge pas le filament ») : la bobine que la mesure a chargée elle-même
    // repart à la fin, réussie ou non, une fois la session finie (consignes remises). Pas pendant une impression, ni dans
    // la série de l'assistant (la bobine suivante prend la place) ; une bobine déjà dans la buse avant la mesure y reste.
    // Jamais le MMU depuis cette pile : M702 mis en file d'injection, il passe dès que M1994 rend la main
    ScopeGuard unload_after = [&rq, load_tried] {
        if (load_tried && !session::in_series() && !marlin_server::is_printing() && loaded_slot() == rq.slot
            && filament_memory::slot_to_unload()) { // sinon M702 demanderait la matière, peut-être sans personne devant
            strlcpy(sequence, "M702 W2", sizeof(sequence));
            std::ignore = inject_sequence();
        }
    };

    // Série de l'assistant : le motif a sa place sur le plateau, sa purge aussi (retour du 23/11 : chaque bobine
    // imprimait au même endroit) ; maillage de la série repris : la buse va directement à sa température d'impression
    if (session::in_series()) {
        const pattern::Rect a = lines.area();
        const auto spot = session::claim(a.width(), a.height());
        if (!spot) {
            fail(Error::no_room);
            return;
        }
        lines = lines_for(rq, lines.count, rq.x + spot->x0 - a.x0, rq.y + spot->y0 - a.y0);
    }
    const auto purge = session::purge_start();
    if (!purge) {
        fail(Error::no_room);
        return;
    }
    if (session::mesh_ready()) {
        t.probe = t.nozzle;
    }

    running = true;
    ScopeGuard not_running = [] { running = false; };
    st_steps = lines.count;
    last = no_run;
    last.slot = rq.slot;

    if (!force_probe::reserve()) { // rendue au tas par la fin de la session
        fail(Error::no_memory);
        return;
    }
    // Réglages remis à la fin, même sur un arrêt de Marlin : PA, mouvements, consignes, maillage (session commune)
    session::Session session(stop_requested);
    fast_moves(rq.params);

    // Plateau et buse ensemble, origine pendant que le plateau chauffe, puis nettoyage et palpage de la zone du motif ;
    // buse à la température de la matière, purge au bord avant pendant la montée, lignes une fois stable (F4-b)
    if (const Error e = prepare_bed(session, lines.area(), t); e != Error::none) {
        fail(e);
        return;
    }
    if (const Error e = heat_and_purge(session, t.nozzle, purge->x, purge->y, purge->dir); e != Error::none) {
        fail(e);
        return;
    }
    const uint32_t stack_free = stack_free_min();

    // CSV facultatif sur la clé : un fichier par emplacement, réécrit à chaque mesure
    FILE *csv = nullptr;
    if (rq.csv && marlin_server::get_media_inserted()) {
        char path[24];
        snprintf(path, sizeof(path), "/usb/OD3D_PA%u.CSV", unsigned(rq.slot + 1));
        csv = fopen(path, "w");
        if (csv) {
            force_probe::csv_printf(csv, "# PA slot %u, %s, %d C, bed %d C, %s, lines %.2fx%.2f X%.1f Y%.1f pitch %.1f, %.2f mm3/s %.2f s, %.2f mm3/s %.2f s, %u cycles, stack %u\n",
                unsigned(rq.slot + 1), material.name.data(), int(t.nozzle), int(t.bed), rq.compact ? "compact" : "large", double(rq.params.bead.width), double(rq.params.bead.height),
                double(rq.x), double(rq.y), double(rq.pitch), double(rq.params.slow_flow), double(rq.params.slow_s), double(rq.params.fast_flow),
                double(rq.params.fast_s), unsigned(rq.params.cycles), unsigned(stack_free));
            force_probe::csv_printf(csv, "# D,k,t_s,x_mm,force_g,e_mm / R,k,lag_s,cost,overshoot,undershoot,amplitude_g,noise,cycles / C,k,confidence,fit,slope,k_lag,k_cost\n");
        }
    }
    ScopeGuard close_csv = [&] {
        if (csv) {
            fclose(csv);
        }
    };
    st_csv = csv != nullptr;

    fail(sweep(session, rq, lines, csv)); // none : terminé
}

// ---- Mesure automatique au départ d'une impression ----

namespace {

    // Motif compact (F4-b) : par emplacement, un bloc : une ligne de purge puis la place de compact_cap lignes (blocs à
    // 5 mm au moins l'un de l'autre, auto_spot())
    constexpr float auto_purge_half = 3.f; ///< demi-largeur de la purge (cordon épais de Prusa)
    constexpr float auto_purge_gap = 6.f; ///< de la purge à la 1re ligne
    constexpr float auto_lead = auto_purge_half + auto_purge_gap; ///< du bord du bloc à la 1re ligne

    Request auto_request(uint8_t slot) {
        Request rq;
        rq.slot = slot;
        make_compact(rq);
        return rq;
    }

    /// Matière de l'emplacement pour la mesure automatique : celle de l'imprimante, sinon (bobine jamais chargée par
    /// l'écran : retour du 24/11, « calibrer pour les différents filaments ») celle que le fichier donne à cet outil
    /// (heuristique de Prusa, la même que pour ses propres décisions pendant l'impression)
    FilamentType auto_type(uint8_t slot) {
        return FilamentType::for_tool_heuristic(VirtualToolIndex::from_raw(slot));
    }

    /// Bloc droit d'un emplacement, en (0, 0) : lignes depuis (0, auto_lead) ; la purge est sous les lignes
    pattern::Rect auto_block(uint8_t slot) {
        return lines_for(auto_request(slot), compact_cap, 0.f, auto_lead).area();
    }

    METRIC_DEF(metric_od3d_pa_auto, "od3d_pa_auto", METRIC_VALUE_CUSTOM, 0, METRIC_DISABLED);

    /// Journal de la mesure automatique d'un emplacement (metric od3d_pa_auto)
    void log_slot(uint8_t slot, Error e) {
        const Record r = record(slot);
        const bool ok = e == Error::none;
        metric_record_custom(&metric_od3d_pa_auto, ",slot=%u error=%ui,k=%.4f,confidence=%ui", unsigned(slot + 1), unsigned(e), double(ok ? k_from_e4(r.k_e4) : 0.f),
            unsigned(ok ? r.confidence : 0));
    }

    /// Le dernier message court pour la ligne d'état de l'écran Impression : déposé par le fil de Marlin sans traduire
    /// ni allouer, traduit et posé par l'interface (gui_step)
    struct Told {
        const char *msgid = nullptr; ///< N_()
        int n = 0; ///< son %d
        std::array<char, 12> k {}; ///< son %s
        std::atomic<uint8_t> serial = 0; ///< impair : message en cours d'écriture
    } told;

    void tell(const char *msgid, int n = 0, const char *k = "") {
        told.serial.fetch_add(1, std::memory_order_acq_rel);
        told.msgid = msgid;
        told.n = n;
        strlcpy(told.k.data(), k, told.k.size());
        told.serial.fetch_add(1, std::memory_order_release);
    }

    void report_slot(uint8_t slot, Error e) {
        log_slot(slot, e);
        if (e == Error::none) {
            char k[12];
            snprintf(k, sizeof(k), "%.4f", double(k_from_e4(record(slot).k_e4)));
            tell(k_for_slot(slot) ? N_("Slot %d PA measured: K = %s") : N_("Slot %d PA unsure (K = %s), slicer PA kept"), int(slot + 1), k); // M-10
        } else {
            tell(N_("Slot %d PA not measured, slicer PA kept"), int(slot + 1));
        }
    }

    /// Points majeurs de la grille, que G29 P1 palpe dans la zone d'impression agrandie (ubl_G29.cpp, dans les deux sens)
    size_t major_points(std::span<float> out, uint8_t count, float (*pos)(uint8_t)) {
        size_t n = 0;
        for (int i = GRID_BORDER; i < count - GRID_BORDER && n < out.size(); i += GRID_MAJOR_STEP) {
            out[n++] = pos(uint8_t(i));
        }
        for (int i = count - 1 - GRID_BORDER; i >= GRID_BORDER && n < out.size(); i -= GRID_MAJOR_STEP) {
            out[n++] = pos(uint8_t(i));
        }
        return n;
    }

    // L'origine Z de G28 est dans la zone palpée près de la purge, que auto_spot() laisse libre
    static_assert(Z_SAFE_HOMING_X_POINT >= 150 && Z_SAFE_HOMING_Y_POINT <= 20);

} // namespace

bool large_pattern() {
    return od3d_store().od3d_pa_large.get();
}

void set_large_pattern(bool set) {
    od3d_store().od3d_pa_large.set(set);
}

AutoMode auto_mode() {
    // L'ancien « à chaque impression » (2) suit la même règle : jamais une couleur qui a déjà un K
    return od3d_store().od3d_pa_auto.get() ? AutoMode::first_print : AutoMode::off;
}

void set_auto_mode(AutoMode mode) {
    od3d_store().od3d_pa_auto.set(uint8_t(mode));
    if (mode != AutoMode::off) {
        set_printer_wins(true);
    }
}

namespace {

    /// Mesure automatique : une seule bobine, celle de la première couche (auto_choice()), décidée par M1994 A avant le fichier.
    /// 30/12 (« il fait deux fois le nivellement du plateau ») : elle passait avant le G-code de départ, avec son origine, son
    /// nettoyage et son palpage à elle, puis le fichier refaisait tout. Elle attend maintenant ceux du fichier (after_g29()) :
    /// son bloc se palpe avec la pièce, puis G29 A la met en file (M1994 P<n> A1), buse déjà en train de monter
    struct AutoPlan {
        uint8_t slot = 0; ///< bobine mesurée ; elle reste dans la buse pour l'impression
        pattern::Rect block {}; ///< place de son bloc (purge, puis lignes), palpée
        bool along_y = false; ///< bloc tourné de 90° (lignes parallèles à Y)
        int16_t bed = 0;
        int16_t nozzle = 0; ///< buse : première couche du fichier pour une impression d'une seule matière ; 0 : celle de la matière
        int16_t probe = 0; ///< buse pendant le palpage
        bool leveled = false; ///< bloc palpé (maillage en mémoire)
        bool started = false; ///< en file, ou en cours
        bool active = false;
    };
    AutoPlan plan;
    char auto_tail[48] = ""; ///< M2030 : ce qui suit la mesure

    /// Lignes de la mesure, dans le bloc ; tourné : X et Y échangés autour du départ des lignes (pattern::Lines::at())
    pattern::Lines auto_lines() {
        const pattern::Rect one = auto_block(plan.slot);
        const pattern::Rect &b = plan.block;
        pattern::Lines lines = plan.along_y ? lines_for(auto_request(plan.slot), compact_cap, b.x0 + auto_lead, b.y0 - one.x0)
                                            : lines_for(auto_request(plan.slot), compact_cap, b.x0 - one.x0, b.y0 + auto_lead);
        lines.along_y = plan.along_y;
        return lines;
    }

    /// Départ de la ligne de purge du bloc (sous les lignes, dans leur sens)
    pattern::Point auto_purge_point(const pattern::Lines &lines) {
        return lines.at(lines.x0, lines.y0 - auto_purge_gap);
    }

    /// Place du chargement, dans le bloc palpé : sur la rangée de la purge, après sa fin (la purge, posée dès son départ,
    /// ne la touche pas ; les lignes passent à auto_purge_gap). Ce que le MMU pousse à l'arrêt (pointe de l'ancien
    /// filament, bout du nouveau) tombe là depuis load_z
    session::LoadSpot auto_load_spot() {
        const pattern::Lines lines = auto_lines();
        const float along = std::min(session::purge_length + 8.f, lines.length + lines.marks - 4.f);
        const pattern::Point p = lines.at(lines.x0 + along, lines.y0 - auto_purge_gap);
        return { p.x, p.y, session::load_z };
    }

    /// L'impression continue (pas d'arrêt en cours)
    bool print_goes_on() {
        return marlin_server::is_printing() && !marlin_server::aborting_or_aborted();
    }

    /// Mesure de la bobine du plan, dans la buse ; stopped : « Passer », pause ou arrêt
    Error measure_auto_slot(bool &stopped) {
        const Request rq = auto_request(plan.slot);
        const pattern::Lines lines = auto_lines();
        Temperatures t = temperatures_for(auto_type(plan.slot).parameters(), plan.nozzle, plan.bed);
        t.probe = plan.probe;
        st_temperature = t.nozzle;

        if (!force_probe::reserve()) { // rendue au tas par la fin de la session
            return Error::no_memory;
        }
        // Réglages remis à la fin ; « Passer » sur l'écran Impression arrête la mesure, l'impression continue
        session::Session session(stop_requested, true);
        fast_moves(rq.params);
        // Le maillage du fichier sert tel quel. Jamais refait ici : le fichier ne palpera plus, et toute l'impression se ferait sur
        // un maillage pris à côté de la pièce. Origine perdue ou maillage refusé : pas de mesure
        if (!plan.leveled || axes_need_homing() || !planner.leveling_active) {
            return Error::leveling;
        }
        st_phase = Phase::bed;
        Error e = error_of(session.heat_bed(t.bed, t.nozzle));

        // Comme le G-code de départ du MMU : au-dessus du début de la purge, purge pendant la montée de la buse ; purge
        // sous les lignes, dans leur sens (le long de Y pour un bloc tourné)
        if (e == Error::none) {
            const pattern::Point purge = auto_purge_point(lines);
            e = heat_and_purge(session, t.nozzle, purge.x, purge.y, 1.f, lines.along_y);
            if (e != Error::none && must_stop()) {
                e = Error::stopped;
            }
        }
        if (e == Error::none) {
            std::ignore = stack_free_min();
            e = sweep(session, rq, lines, nullptr);
        }
        stopped = must_stop(); // avant la fin de la session (« Passer » n'est lu que pendant)
        return e;
    }

    /// Emplacement de la première couche : celui de l'outil de départ (premier T du fichier, T[initial_tool] du G-code de
    /// départ de PrusaSlicer), sinon celui de la seule couleur d'un fichier sans T ; après la correspondance des outils
    std::optional<uint8_t> first_layer_slot(uint8_t used) {
        if (const std::optional<uint8_t> tool = GCodeInfo::getInstance().get_first_tool()) {
            if (*tool < GcodeToolIndex::count) {
                if (const auto virtual_tool = stdext::get_optional<VirtualToolIndex>(GcodeToolIndex::from_raw(*tool).to_virtual())) {
                    return virtual_tool->to_raw();
                }
            }
            return std::nullopt;
        }
        return std::popcount(used) == 1 ? std::optional<uint8_t>(uint8_t(std::countr_zero(used))) : std::nullopt;
    }

    /// Dit une fois pourquoi la règle ne mesure rien : plusieurs couleurs à calibrer, ou la seule hors de la première couche
    void tell_not_measured(uint8_t uncalibrated) {
        if (const int n = std::popcount(uncalibrated); n > 1) {
            tell(N_("PA not measured: %d colors to calibrate, measure them on their sheets"), n);
        } else if (n == 1) {
            tell(N_("PA not measured: slot %d not on the 1st layer, see its sheet"), std::countr_zero(uncalibrated) + 1);
        }
    }

} // namespace

void calibrate_auto() {
    plan = {};
    const AutoMode mode = auto_mode();
    // REGL-11 : « PA de l'imprimante prime » sur Non, le résultat ne serait jamais appliqué : pas de mesure pour rien
    if (mode == AutoMode::off || !printer_wins() || running || !marlin_server::is_printing()) {
        return;
    }

    // Emplacements de l'impression (après la correspondance des outils) ; une seule matière dans le fichier : sa
    // température de première couche vaut pour la mesure (F4-b ; le fichier ne donne pas la température de chaque outil)
    struct {
        uint8_t used = 0;
        const char *material = nullptr;
        bool single_material = true;
    } scan; // une seule capture : la place de l'inplace_function est comptée
    GCodeInfo::getInstance().for_each_used_extruder([&scan](GcodeToolIndex, VirtualToolIndex tool, const GCodeInfo::ExtruderInfo &info) {
        if (tool.to_raw() < VirtualToolIndex::count) {
            scan.used |= uint8_t(1u << tool.to_raw());
        }
        scan.single_material = scan.single_material && (!scan.material || info.filament_name == scan.material);
        scan.material = info.filament_name.data();
    });
    // Rien à mesurer pour une couleur qui a un K valable (même critère que « PA à mesurer » et l'assistant), ni pour un
    // flexible (jamais mesuré, M-09)
    uint8_t settled = 0;
    for (uint8_t slot = 0; slot < VirtualToolIndex::count; ++slot) {
        if (measured(slot) || flexible(slot) || record(slot).tried()) {
            settled |= uint8_t(1u << slot);
        }
    }
    const AutoChoice choice = auto_choice(mode, scan.used, settled, first_layer_slot(scan.used));
    if (!choice.slot) {
        tell_not_measured(choice.uncalibrated);
        return;
    }
    const uint8_t slot = *choice.slot;
    // Matière inconnue même du fichier : pas de température sûre, pas de mesure ; on le dit
    if (!VirtualToolIndex::from_raw(slot).is_enabled() || !auto_type(slot)) {
        report_slot(slot, Error::not_loaded);
        return;
    }
    const auto skip = [slot](Error e, const char *message) {
        log_slot(slot, e);
        tell(message);
    };
    const bool mmu = config_store().mmu2_enabled.get();
    if (mmu && !mmu_ready()) {
        skip(Error::mmu, N_("PA not measured: MMU not ready"));
        return;
    }
    if (!mmu && loaded_slot() != slot) { // CALIB-8 : sans MMU, jamais la demande de chargement de Prusa au départ (lancé à distance)
        report_slot(slot, Error::not_loaded);
        return;
    }
    const auto area = GCodeInfo::getInstance().get_bed_preheat_area(); // M555 du fichier, lu avant l'impression
    if (!area) {
        skip(Error::no_area, N_("PA not measured: no print area in the G-code"));
        return;
    }

    // Place du bloc (purge, puis lignes) libre autour de la pièce, tourné de 90° s'il ne tient pas droit
    const pattern::Rect one = auto_block(slot);
    std::array<float, 2 * GRID_MAX_POINTS_X> xs; // M1994 A n'attend rien : pas besoin de mémoire statique
    std::array<float, 2 * GRID_MAX_POINTS_Y> ys;
    const size_t nx = major_points(xs, GRID_MAX_POINTS_X, unified_bed_leveling::mesh_index_to_xpos);
    const size_t ny = major_points(ys, GRID_MAX_POINTS_Y, unified_bed_leveling::mesh_index_to_ypos);
    const pattern::Rect print { area->a.x, area->a.y, area->b.x, area->b.y };
    const auto block = auto_place(plan.along_y, session::printable_zone(), print, one.width(), one.y1, std::span(xs.data(), nx), std::span(ys.data(), ny),
        MESH_X_DIST * GRID_MAJOR_STEP, MESH_Y_DIST * GRID_MAJOR_STEP);
    if (!block) {
        skip(Error::no_room, N_("PA not measured: no room beside the print"));
        return;
    }

    // Températures que l'impression utilisera vraiment, préréglage prioritaire compris (preset_priority) : plateau et buse
    // du G-code de départ, celle de l'outil de départ s'il y a plusieurs matières ; palpage à la température de palpage de
    // la matière
    const GCodeInfo &gcode_info = GCodeInfo::getInstance();
    int16_t file_nozzle = int16_t(gcode_info.get_hotend_preheat_temp().value_or(0));
    if (const auto first = gcode_info.get_first_tool(); !scan.single_material && first && *first < GcodeToolIndex::count) {
        const auto &temps = gcode_info.get_extruder_info(GcodeToolIndex::from_raw(*first)).od3d_temps;
        file_nozzle = temps.first_nozzle > 0 ? temps.first_nozzle : temps.nozzle;
    }
    const FilamentTypeParameters material = auto_type(slot).parameters();
    plan.slot = slot;
    plan.block = *block;
    plan.probe = temperatures_for(material, 0, 0).probe;
    plan.bed = temperatures_for(material, 0, plate::for_print(preset_priority::bed_for_print(int16_t(gcode_info.get_bed_preheat_temp().value_or(0)), true))).bed;
    plan.nozzle = preset_priority::nozzle_for_print(file_nozzle, true); // 0 (fichier sans température) : celle de la matière
    plan.active = true;
}

namespace {
    /// Le bloc de la mesure, palpé avec la pièce ; les points déjà connus ne sont pas refaits (C)
    void probe_auto_block() {
        const pattern::Rect bed { 0.f, 0.f, float(X_BED_SIZE), float(Y_BED_SIZE) };
        const pattern::Rect probe = pattern::probe_rect(plan.block, MESH_X_DIST * GRID_MAJOR_STEP, MESH_Y_DIST * GRID_MAJOR_STEP, bed);
        if (probe.empty()) {
            return;
        }
        char cmd[64];
        snprintf(cmd, sizeof(cmd), "G29 P1 X%.1f Y%.1f W%.1f H%.1f C", double(probe.x0), double(probe.y0), double(probe.width()), double(probe.height()));
        live::set(N_("Probing the bed under the test lines"));
        GcodeSuite::process_subcommands_now(cmd);
        plan.leveled = !ubl.g29_probing_failed && !planner.draining();
    }

    /// Bobine pas dans la buse : chargement de Prusa sur sa place palpée, buse amenée là même si M701 ne se gare pas (retours
    /// du 24/11 et du 25/11) ; puis la mesure, avant la ligne suivante du fichier. Déjà dans la buse : ni chargement ni purge
    /// de Prusa, la purge posée de la mesure amorce
    void start_auto() {
        const uint8_t slot = plan.slot;
        if (config_store().mmu2_enabled.get() && !mmu_ready()) {
            plan.active = false;
            log_slot(slot, Error::mmu);
            tell(N_("PA not measured: MMU not ready"));
            return;
        }
        if (const int16_t bed = thermalManager.degTargetBed(); bed > 0) {
            plan.bed = bed; // celle du fichier, ou choisie à la main entre-temps
        }
        char filament[16];
        const session::LoadSpot spot = auto_load_spot();
        const bool load = loaded_slot() != slot;
        if (!auto_step_sequence(sequence, slot, load ? filament_param(slot, filament) : nullptr, LoadPark { spot.x, spot.y, spot.z }, auto_tail) || !inject_sequence()) {
            plan.active = false; // file d'injection pleine : l'impression continue avec le PA du trancheur
            log_slot(slot, Error::mmu);
            return;
        }
        plan.started = true;
        if (load) {
            session::set_load_spot(spot);
        }
    }
} // namespace

void after_g29() {
    if (!plan.active || plan.started || !print_goes_on() || planner.draining() || ubl.g29_probing_failed) {
        return;
    }
    if (parser.seen('A')) {
        plan.leveled ? start_auto() : drop_auto_plan();
    } else if (parser.seenval('P') && parser.value_int() == 1 && !parser.seen('C')) {
        plan.leveled = false; // un nouveau maillage commence
        probe_auto_block();
    }
}

bool auto_waiting() {
    return plan.active && !plan.started && plan.leveled;
}

bool auto_started() {
    return plan.active && plan.started;
}

void set_auto_tail(const char *gcode) {
    strlcpy(auto_tail, gcode, sizeof(auto_tail));
}

void calibrate_auto_step(uint8_t slot) {
    if (!plan.active || plan.slot != slot) {
        return; // pas la mesure attendue (G-code tapé à la main, impression d'avant)
    }
    plan.active = false;
    session::set_load_spot(std::nullopt); // pas prise (chargement sauté) : ne servira pas à un chargement plus tard
    if (!print_goes_on()) {
        log_slot(slot, Error::stopped); // impression arrêtée pendant le chargement : Prusa s'occupe de la fin
        return;
    }
    stop_requested = false;
    running = true;
    ScopeGuard not_running = [] { running = false; ++runs; };
    begin(slot);
    bool stopped = false;
    // Chargement de Prusa déjà tenté : sans la bobine dans la buse, pas de seconde tentative
    const Error e = loaded_slot() == slot ? measure_auto_slot(stopped) : Error::load_failed;
    fail(e);
    report_slot(slot, e);
    // Mesurée pour rien, ou « Passer » : pas de nouveau à l'impression suivante. Chauffe, origine, chargement : elle n'a pas eu lieu
    const bool passed = e == Error::stopped && marlin_vars().print_state.get() == marlin_server::State::Printing; // ni pause, ni arrêt
    if (passed || e == Error::weak_signal || e == Error::no_crossing || e == Error::too_few_points || e == Error::out_of_range || e == Error::low_confidence || e == Error::no_force) {
        set_record(slot, { .confidence = Record::auto_failed });
    }
    // La bobine reste dans la buse : le T de départ du G-code la reprend telle quelle. La buse reste chaude (la session ne
    // remet pas la consigne d'avant) : le G-code de départ ne la fait pas redescendre pour le palpage (N-01, M-03) ; le
    // recul laissé par la mesure revient avec celui du verrou, avant la purge du départ
    const bool hold = plan.leveled && print_goes_on();
    start_hold = { .active = hold, .carry_mm = hold ? session::left_retracted_mm() : 0.f };
    if (hold && can_retract()) {
        // Recul tout de suite : avant le nettoyage de la buse et le premier palpage, quel que soit l'ordre des demandes
        // de température du G-code de départ (retour du 25/11 : « quand l'imprimante nivelle le plateau tout soit bien »)
        start_hold.retracted = true;
        hidden_e_move(-start_hold_retract_mm);
    }
}

bool auto_active() {
    return plan.active;
}

static void forget_auto_plan() {
    plan = {};
    auto_tail[0] = '\0';
}

static void drop_auto_plan() {
    if (plan.active && !plan.started) {
        plan.active = false;
        report_slot(plan.slot, Error::leveling);
    }
}

namespace {
    /// Paramètres d'un texte (« %d », « %s » ; « %% » n'en est pas un). FormatBuilder arrête le firmware
    /// (std::terminate, « aborted ») sur un paramètre de trop : retour du 16/12, « aborted 08163E43 » au départ de chaque
    /// impression multicouleur (« PA non mesuré : %d couleurs à calibrer » recevait n et k). Les traductions ont les
    /// mêmes paramètres que l'anglais (traductions_od3d.py controle, en CI)
    constexpr uint8_t param_count(const char *msgid) {
        uint8_t count = 0;
        for (const char *c = msgid; *c; ++c) {
            if (*c != '%') {
                continue;
            }
            if (c[1] == '%') {
                ++c;
            } else {
                ++count;
            }
        }
        return count;
    }
    static_assert(param_count("PA not measured: MMU not ready") == 0);
    static_assert(param_count("PA not measured: %d colors to calibrate, measure them on their sheets") == 1);
    static_assert(param_count("Slot %d PA measured: K = %s") == 2);
    static_assert(param_count("100%% %d") == 1);
} // namespace

void gui_step() {
    // 19/12 : « Annuler » arrête aussi le chargement de la mesure, dès qu'il commence (avant, l'écran la disait finie pendant que
    // le MMU chargeait encore) ; une seule fois. Plus rien ne tourne depuis 3 s : la suite n'est plus en file, elle est oubliée
    static bool load_stopped = false;
    static uint32_t busy_ms = 0;
    const uint32_t now_ms = ticks_ms();
    if (!stop_requested || !followup) {
        load_stopped = false;
        busy_ms = now_ms;
    } else {
        load_stopped = load_stopped || (load_cancel::instance.available() && load_cancel::instance.request());
        if (load_cancel::instance.can_give_up() || marlin_vars().is_processing) {
            busy_ms = now_ms;
        } else if (ticks_diff(now_ms, busy_ms) > 3'000) {
            followup = false;
            stop_requested = false;
        }
    }
    static uint8_t seen = 0;
    const uint8_t serial = told.serial.load(std::memory_order_acquire);
    if (serial == seen || (serial & 1) || !told.msgid) {
        return;
    }
    const char *msgid = told.msgid;
    const int n = told.n;
    const std::array<char, 12> k = told.k;
    if (told.serial.load(std::memory_order_acquire) != serial) {
        return; // un autre message arrive : au tour suivant
    }
    seen = serial;
    StringViewUtf8Parameters<16> params;
    char text[72];
    const string_view_utf8 translated = _(msgid);
    translated.copyToRAM(text, sizeof(text));
    switch (param_count(text)) { // pas dans msgid : ses caractères ne sont pas dans le firmware (texts_od3d.hpp)
    case 0:
        break;
    case 1:
        translated.formatted(params, n).copyToRAM(text, sizeof(text)); // toujours « %d » (tell)
        break;
    default:
        translated.formatted(params, n, k.data()).copyToRAM(text, sizeof(text)); // « %d … %s »
        break;
    }
    if (char *copy = strdup(text)) {
        print_status_message().show_temporary<PrintStatusMessage::custom>({ std::shared_ptr<const char[]>(copy, [](char *str) { free(str); }) });
    }
}

} // namespace od3d::pa
