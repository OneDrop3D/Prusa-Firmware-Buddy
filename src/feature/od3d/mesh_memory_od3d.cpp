/// @file
#include "mesh_memory_od3d.hpp"
#include "mesh_memory_math_od3d.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <ctime>

#include <config_store/store_instance.hpp>
#include <feature/bedlevel/bedlevel.h>
#if OD3D_MESH_MEMORY() // l'INDX n'a pas la compensation de dilatation
    #include <feature/nozzle_thermal_compensation/nozzle_thermal_compensation.hpp>
#endif
#include <common/marlin_server.hpp>
#include <metric.h>
#include <module/motion.h>
#include <module/probe.h>
#include <module/temperature.h>
#include <tool_index.hpp>
#include <option/has_chamber_api.h>
#include <option/has_hotend_type_support.h>
#include <option/has_sheet_profiles.h>
#include <feature/od3d/store_od3d.hpp>
#if HAS_CHAMBER_API()
    #include <feature/chamber/chamber.hpp>
#endif

#if OD3D_MESH_MEMORY()
static_assert(GRID_MAJOR_POINTS_X == od3d::mesh_memory::majors_x && GRID_MAJOR_POINTS_Y == od3d::mesh_memory::majors_y);
static_assert(GRID_BORDER + (GRID_MAJOR_POINTS_X - 1) * GRID_MAJOR_STEP == GRID_MAX_POINTS_X - 1 - GRID_BORDER);
static_assert(GRID_BORDER + (GRID_MAJOR_POINTS_Y - 1) * GRID_MAJOR_STEP == GRID_MAX_POINTS_Y - 1 - GRID_BORDER);
static_assert(od3d::mesh_memory::age_choices.back() == od3d::mesh_memory::chosen_max_age_hours);

namespace od3d::mesh_memory {

uint8_t max_age_hours() {
    return od3d_store().od3d_mesh_reuse_hours.get();
}

void set_max_age_hours(uint8_t hours) {
    od3d_store().od3d_mesh_reuse_hours.set(hours);
}

void forget() {
    od3d_store().od3d_mesh.set(Record {});
}

bool has_mesh() {
    return !od3d_store().od3d_mesh.get().empty();
}

namespace {

    METRIC_DEF(metric_od3d_mesh, "od3d_mesh", METRIC_VALUE_CUSTOM, 0, METRIC_DISABLED);

    // Hors de la pile de G29 (fil de Marlin, un G29 à la fois)
    Record stored; ///< maillage gardé, relu par restore()
    Record fresh; ///< conditions (et maillage, par snapshot()) de maintenant
    uint64_t restored = 0; ///< points remis par restore(), à corriger par verify()
    bool chain = false; ///< dernier G29 P1 sans C : zone de l'impression, gardé ou repris (son extension C s'y ajoute)
    uint32_t chain_time = 0; ///< date du maillage de cette suite
    PrintChoice choice; ///< « Maillage » d'« Avant l'impression » pour l'impression demandée

    // S3 : écrits par le fil de Marlin, lus par l'interface
    std::atomic<int8_t> bump_at = -1; ///< point signalé, -1 : aucun
    std::atomic<bool> bump_new = false; ///< pas encore annoncé
    Highest highest;

    float &z_of(size_t i) {
        return unified_bed_leveling::z_values[GRID_BORDER + (i % majors_x) * GRID_MAJOR_STEP][GRID_BORDER + (i / majors_x) * GRID_MAJOR_STEP];
    }

    xy_pos_t pos_of(size_t i) {
        return { unified_bed_leveling::mesh_index_to_xpos(GRID_BORDER + (i % majors_x) * GRID_MAJOR_STEP),
            unified_bed_leveling::mesh_index_to_ypos(GRID_BORDER + (i / majors_x) * GRID_MAJOR_STEP) };
    }

    /// Points que probe_major_points() palperait dans area (même tri : atteignables par la sonde, dans la zone)
    uint64_t needed(const PrintArea::rect_t &area) {
        uint64_t m = 0;
        for (size_t i = 0; i < majors; ++i) {
            const xy_pos_t p = pos_of(i);
            if (position_is_reachable_by_probe(p.x, p.y) && area.contains(p)) {
                m |= major_bit(i);
            }
        }
        return m;
    }

    /// Points majeurs valides du maillage actuel (comme probe_major_points : ni NAN, ni 0)
    uint64_t valid_now() {
        uint64_t m = 0;
        for (size_t i = 0; i < majors; ++i) {
            if (std::isfinite(z_of(i)) && z_of(i) != 0.f) {
                m |= major_bit(i);
            }
        }
        return m;
    }

    uint32_t now_s() {
        const time_t t = time(nullptr);
        return t > 1'600'000'000 ? uint32_t(t) : 0; // heure pas encore reçue : inconnue
    }

    /// Ce qui rend un maillage valable, relevé maintenant (plateau mesuré, consigne de la buse de palpage...)
    [[gnu::noinline]] void conditions(Record &r) {
        r = Record {};
        r.version = Record::current_version;
        r.time = now_s();
        r.bed_c10 = to_c10(thermalManager.degBed());
    #if HAS_CHAMBER_API()
        r.chamber_c10 = to_c10(buddy::chamber().current_temperature().value_or(NAN));
    #endif
        const PhysicalToolIndex tool = PhysicalToolIndex::from_raw(0);
        r.probe_c = int16_t(thermalManager.degTargetHotend(tool));
        r.probe_offset_um = to_um(probe_offset.z);
        r.nozzle_um = uint16_t(std::lround(std::clamp(config_store().get_nozzle_diameter(tool), 0.f, 5.f) * 1000.f));
        r.flags = (config_store().get_nozzle_is_hardened(tool) ? 1 : 0) | (config_store().get_nozzle_is_high_flow(tool) ? 2 : 0)
            | (buddy::nozzle_thermal_compensation::is_enabled() ? 4 : 0) | (od3d_store().od3d_nozzle_e3d.get() ? 8 : 0);
    #if HAS_EXPANSION_JOINTS_GEN_2()
        r.flags |= config_store().ejg2_installed.get() ? 16 : 0; // le plateau a été démonté pour les poser
    #endif
    #if HAS_HOTEND_TYPE_SUPPORT()
        r.hotend = uint8_t(config_store().hotend_type.get(tool.to_raw()));
    #endif
    #if HAS_SHEET_PROFILES()
        r.sheet = config_store().active_sheet.get();
    #endif
    }

    void note(const char *event, Refusal refusal, float offset_mm = 0.f, float spread_mm = 0.f) {
        metric_record_custom(&metric_od3d_mesh, ",event=%s refusal=%ui,offset=%.4f,spread=%.4f", event, unsigned(refusal), double(offset_mm), double(spread_mm));
    }

    /// Les points majeurs du maillage actuel et les conditions de maintenant, dans fresh
    [[gnu::noinline]] void snapshot() {
        conditions(fresh);
        fresh.valid = valid_now();
        for (size_t i = 0; i < majors; ++i) {
            fresh.z_um[i] = (fresh.valid & major_bit(i)) ? to_um(z_of(i)) : 0;
        }
    }

    /// Garde fresh, daté de when
    void store(uint32_t when) {
        fresh.time = when;
        stored = fresh;
        od3d_store().od3d_mesh.set(fresh);
        note("stored", Refusal::none);
    }

    /// S3 : un point de fresh bien plus haut que les autres ? Signalé à l'interface, sans toucher au maillage ni à
    /// l'impression. Comparé au maillage gardé s'il a été palpé dans les mêmes conditions et couvre tous ces points.
    /// Un maillage signalé n'est pas gardé, et l'ancien est oublié : repris sur 4 points de contrôle, il garderait une
    /// bosse nettoyée depuis, ou n'en verrait pas une encore là
    [[gnu::noinline]] bool warn_bump() {
        stored = od3d_store().od3d_mesh.get();
        const bool kept = compare(stored, fresh, max_age_s(0, true)) == Refusal::none && !(fresh.valid & ~stored.valid);
        const Bump b = find_bump(fresh, kept ? &stored : nullptr);
        if (b.um > highest.um) {
            highest = { b.um, kept };
        }
        if (!b.found) {
            return false;
        }
        note("bump", Refusal::none, from_um(b.um));
        chain = false;
        auto &item = od3d_store().od3d_mesh;
        item.set(item.default_val); // forget(), sans second Record sur la pile
        bump_at = int8_t(b.at);
        bump_new = true;
        return true;
    }

} // namespace

bool offered() {
    Record now; // fil de l'interface : 128 octets sur sa pile
    conditions(now);
    return compare_before_print(od3d_store().od3d_mesh.get(), now, max_age_s(max_age_hours(), true)) == Refusal::none;
}

void choose_for_next_print(bool reuse) {
    choice.choose(reuse);
}

void on_print_request() {
    choice.on_print_request();
    bump_at = -1;
    highest = {};
}

std::optional<BumpAt> bump() {
    const int8_t at = bump_at;
    if (at < 0) {
        return std::nullopt;
    }
    const xy_pos_t p = pos_of(size_t(at));
    return BumpAt { int16_t(std::lround(p.x)), int16_t(std::lround(p.y)) };
}

std::optional<BumpAt> take_bump() {
    return bump_new.exchange(false) ? bump() : std::nullopt;
}

Highest highest_point() {
    return highest;
}

uint64_t restore(const PrintArea::rect_t &probe_area) {
    restored = 0;
    // MOUV-9 : le choix ne vaut que pendant l'impression demandée, pas pour une mesure faite après elle
    const uint32_t age_s = max_age_s(max_age_hours(), marlin_server::is_printing() ? choice.current() : std::nullopt);
    if (age_s == 0) {
        return 0; // réglage désactivé sans choix, ou « Maillage : nouveau »
    }
    stored = od3d_store().od3d_mesh.get();
    conditions(fresh);
    const uint64_t need = needed(probe_area);
    Refusal refusal = compare(stored, fresh, age_s);
    if (refusal == Refusal::none) {
        refusal = covers(stored, need);
    }
    if (refusal != Refusal::none) {
        note("refused", refusal);
        return 0;
    }
    unified_bed_leveling::invalidate();
    for (size_t i = 0; i < majors; ++i) {
        if (stored.valid & major_bit(i)) {
            z_of(i) = from_um(stored.z_um[i]);
        }
    }
    const uint64_t checks = pick_checks(need);
    for (size_t i = 0; i < majors; ++i) {
        if (checks & major_bit(i)) {
            z_of(i) = NAN; // palpé de nouveau par G29
        }
    }
    restored = stored.valid & ~checks;
    return checks;
}

bool verify(uint64_t checks) {
    static std::array<float, majors> fresh; // hors de la pile de G29
    fresh.fill(NAN);
    for (size_t i = 0; i < majors; ++i) {
        if (checks & major_bit(i)) {
            fresh[i] = z_of(i);
        }
    }
    const Check c = evaluate(stored, checks, fresh);
    if (c.refusal != Refusal::none) {
        note("check_failed", c.refusal, c.offset_mm, c.spread_mm);
        unified_bed_leveling::invalidate();
        restored = 0;
        return false;
    }
    // Écart moyen : l'origine Z de cette impression (sa dispersion) ; les points de contrôle gardent leur palpage
    for (size_t i = 0; i < majors; ++i) {
        if (restored & major_bit(i)) {
            z_of(i) = from_um(stored.z_um[i]) + c.offset_mm;
        }
    }
    restored = 0;
    note("reused", Refusal::none, c.offset_mm, c.spread_mm);
    return true;
}

void on_probed(bool extend, bool print_area, bool reused) {
    if (ubl.g29_probing_failed) {
        chain = false;
        return;
    }
    if (!extend) {
        // Seul le maillage d'une impression est gardé ; repris, il garde sa date (il vieillit depuis son palpage).
        // Gardé même réglage désactivé : « Avant l'impression » peut proposer de le reprendre (128 octets par impression)
        chain_time = reused ? stored.time : now_s();
        chain = print_area && chain_time != 0;
        if (print_area && !reused) { // repris : contrôlé quand il a été palpé
            snapshot();
            if (!warn_bump() && chain) {
                store(chain_time);
            }
        }
        return;
    }
    // Extension près de la purge, juste après : ajoutée au maillage gardé si elle a palpé des points nouveaux
    if (chain && (valid_now() & ~stored.valid)) {
        snapshot();
        fresh.probe_c = stored.probe_c; // M2030 : buse déjà en route vers l'impression ; la correction ramène tout à 170 °C
        if (!warn_bump()) {
            store(chain_time);
        }
    }
}

} // namespace od3d::mesh_memory

#else // CORE One L, INDX : rien n'est gardé ni repris (mesh_memory_od3d.hpp)

namespace od3d::mesh_memory {

uint8_t max_age_hours() { return 0; }
void set_max_age_hours(uint8_t) {}
void forget() {}
bool has_mesh() { return false; }
bool offered() { return false; }
void choose_for_next_print(bool) {}
void on_print_request() {}
uint64_t restore(const PrintArea::rect_t &) { return 0; }
bool verify(uint64_t) { return false; }
void on_probed(bool, bool, bool) {}
std::optional<BumpAt> bump() { return std::nullopt; }
std::optional<BumpAt> take_bump() { return std::nullopt; }
Highest highest_point() { return {}; }

} // namespace od3d::mesh_memory

#endif
