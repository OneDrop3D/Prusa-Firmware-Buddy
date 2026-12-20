/// @file
#include "preset_priority_od3d.hpp"

#include <atomic>
#include <Marlin/src/gcode/queue.h>
#include <gcode_info.hpp>
#include <marlin_server.hpp>
#include <module/planner.h>
#include <module/temperature.h>
#include <timing.h>
#include <utility>
#include <feature/od3d/store_od3d.hpp>
#include <feature/od3d/plate_od3d.hpp>
#if HAS_CHAMBER_API()
    #include <feature/chamber/chamber.hpp>
#endif
#include <option/has_cancel_object.h>
#include <option/has_mmu2.h>
#if HAS_MMU2()
    #include "hand_temps_od3d.hpp"
#endif
#if HAS_CANCEL_OBJECT()
    #include <feature/cancel_object/cancel_object.hpp>
#endif

namespace od3d::preset_priority {

namespace {

    // Thread de Marlin seulement ; oubliés par une coupure de courant (awaits_file)
    TowerGuard tower;
    bool chamber_hand = false; ///< cible choisie à la main pendant cette impression : elle a le dernier mot

    /// Consignes posées par un préréglage, lues par l'interface ; 0 : la dernière vient d'ailleurs
    std::array<std::atomic<int16_t>, param_count> applied {};

    bool queued_from_file() {
        return queue.od3d_from_file() && marlin_server::is_printing();
    }

    bool file_known() {
        const GCodeInfo &info = GCodeInfo::getInstance();
        return info.is_loaded() && !info.is_od3d_stylo();
    }

    /// Valeurs prioritaires de la matière d'un outil ; 0 : le fichier garde la main
    struct Wish {
        int16_t nozzle = 0, bed = 0;
        ChamberDemand chamber {};
    };

    Wish wish(VirtualToolIndex tool, std::string_view material) {
        Wish w;
        const FilamentType spool = FilamentType::for_tool(tool);
        const FilamentType named = spool == FilamentType::none || spool.matches(material) ? FilamentType::from_name(material) : FilamentType::none;
        const auto *preset = std::get_if<PresetFilamentType>(&named);
        const FilamentTypeParameters p = (preset ? named : spool).parameters();
#if HAS_CHAMBER_API()
        w.chamber.max = int16_t(p.chamber_max_temperature.value_or(0));
#endif
        if (!preset) {
            return w; // filament de l'utilisateur, ou une autre matière que celle du fichier
        }
        const Masks m = od3d_store().od3d_preset_priority.get();
        const uint8_t id = std::to_underlying(*preset);
        w.nozzle = wins(m, Param::nozzle, id) ? p.nozzle_temperature : 0;
        w.bed = wins(m, Param::bed, id) ? p.heatbed_temperature : 0; // 0 (« Arrêt ») ou chambre « Aucun » : le fichier
#if HAS_CHAMBER_API()
        w.chamber.max = chamber_limit(*preset);
        w.chamber.preset = wins(m, Param::chamber, id) ? int16_t(p.chamber_target_temperature.value_or(0)) : 0;
#endif
        return w;
    }

    /// Ce que le fichier demande à chaque outil employé
    void read_demands(Demands &d) {
        GCodeInfo &info = GCodeInfo::getInstance();
        const bool is_bed = d.param == Param::bed;
        d.start = int16_t((is_bed ? info.get_bed_preheat_temp() : info.get_hotend_preheat_temp()).value_or(0));
        if (const auto first = info.get_first_tool(); first && *first < GcodeToolIndex::count) {
            const FileTemps &t = info.get_extruder_info(GcodeToolIndex::from_raw(*first)).od3d_temps;
            d.start_other = is_bed ? t.bed : t.nozzle;
        }
        info.for_each_used_extruder([&d](GcodeToolIndex gcode_tool, VirtualToolIndex tool, const GCodeInfo::ExtruderInfo &extruder) {
            d.add(tool, extruder.filament_name, extruder.od3d_temps);
            d.list[d.n - 1].tool = gcode_tool.to_raw();
        });
    }

    /// Un seul objet dans le fichier (M486 en tête), ou on ne sait pas
    bool one_object() {
#if HAS_CANCEL_OBJECT()
        return buddy::cancel_object().object_count() <= 1;
#else
        return true;
#endif
    }

    int16_t heater(Param p, int16_t requested) {
        if (requested <= 0 || !file_known()) {
            return requested;
        }
        Demands d { .param = p };
        read_demands(d);
        std::optional<int16_t> v;
        if (p != Param::nozzle || d.n != 1 || tower.allows(requested, d.list[0], planner.max_printed_z > 0, one_object())) {
            v = target(requested, d.used());
        }
        applied[p] = v.value_or(0);
        const int16_t out = v.value_or(requested);
#if HAS_MMU2()
        if (p == Param::nozzle && queued_from_file()) {
            return hand_temps::for_print(requested, out, d.used()); // choisie à la main : elle a le dernier mot
        }
#endif
        return out;
    }

} // namespace

// ---- Tous threads ----

bool enabled(Param p, PresetFilamentType preset) {
    return wins(od3d_store().od3d_preset_priority.get(), p, std::to_underlying(preset));
}

void set_enabled(Param p, PresetFilamentType preset, bool on) {
    od3d_store().od3d_preset_priority.set(with(od3d_store().od3d_preset_priority.get(), p, std::to_underlying(preset), on));
}

int16_t chamber_limit([[maybe_unused]] PresetFilamentType preset) {
#if HAS_CHAMBER_API()
    const auto max = [](const FilamentTypeParameters &p) { return int16_t(p.chamber_max_temperature.value_or(0)); };
    const int16_t prusa = max(preset_filament_parameters(preset)), user = max(FilamentType(preset).parameters());
    return prusa > 0 && user > 0 ? std::min(prusa, user) : std::max(prusa, user);
#else
    return 0;
#endif
}

void Demands::add(VirtualToolIndex spool, std::string_view material, const FileTemps &t) {
    const bool is_bed = param == Param::bed;
    const int16_t other = is_bed ? t.bed : t.nozzle;
    if (!start_other) {
        start_other = other; // sans T dans le fichier : le premier outil employé
    }
    if (n < list.size()) {
        const Wish w = wish(spool, material);
        list[n++] = { other, first_layer(is_bed ? t.first_bed : t.first_nozzle, other, start, start_other), is_bed ? w.bed : w.nozzle };
    }
}

void ChamberDemands::add(VirtualToolIndex spool, std::string_view material) {
    if (n < list.size()) {
        list[n++] = wish(spool, material).chamber;
    }
}

int16_t ChamberDemands::target() const {
#if HAS_CHAMBER_API()
    const auto can = buddy::chamber().capabilities();
    const int16_t v = can.temperature_control_at_this_moment() ? chamber_target(used()) : 0;
    return can.max_temp ? std::min(v, int16_t(*can.max_temp)) : v;
#else
    return 0;
#endif
}

int16_t file_nozzle(GcodeToolIndex tool) {
    Demands d { .param = Param::nozzle };
    read_demands(d);
    for (const Demand &x : d.used()) {
        if (x.tool == tool.to_raw()) {
            return target(x.other, d.used()).value_or(x.other);
        }
    }
    return 0;
}

bool shown(Param p, int celsius) {
    return celsius > 0 && applied[p] == celsius && marlin_server::is_printing();
}

// ---- Thread de Marlin ----

int16_t nozzle_for_print(int16_t requested, bool trusted) {
    return trusted || queued_from_file() ? heater(Param::nozzle, requested) : requested;
}

int16_t bed_for_print(int16_t requested, bool trusted) {
    return trusted || queued_from_file() ? heater(Param::bed, requested) : requested;
}

#if HAS_CHAMBER_API()

namespace {
    /// Les matières du fichier ; vide s'il n'est pas lu
    ChamberDemands chamber_demands() {
        ChamberDemands d;
        if (file_known()) {
            GCodeInfo::getInstance().for_each_used_extruder([&d](GcodeToolIndex, VirtualToolIndex tool, const GCodeInfo::ExtruderInfo &info) { d.add(tool, info.filament_name); });
        }
        return d;
    }
} // namespace

PrusaGcodeSuite::M141Args chamber_for_print(PrusaGcodeSuite::M141Args args) {
    if (!queued_from_file()) {
        if (marlin_server::is_printing()) {
            chamber_by_hand(); // M141 de Connect (injecté) ou de la console
        }
        return args;
    }
    int16_t want = chamber_demands().target();
    if (want <= 0) {
        return args;
    }
    if (chamber_hand) {
        want = int16_t(buddy::chamber().target_temperature().value_or(0));
    }
    const auto order = chamber_order(int16_t(args.target_temp), want, args.wait_for_heating, args.wait_for_cooling,
        buddy::chamber().current_temperature().value_or(0), thermalManager.degTargetBed() > 0);
    if (order) {
        args.target_temp = order->target;
        args.od3d_wait_temp = order->wait;
        applied[Param::chamber] = chamber_hand ? 0 : order->target;
    }
    return args;
}

std::optional<uint8_t> vents_target(std::optional<uint8_t> prusa) {
    const ChamberDemands d = chamber_demands();
    const int16_t want = !chamber_hand && all_have_target(d.used()) ? d.target() : 0;
    return want > 0 ? std::optional(uint8_t(want)) : prusa;
}

void chamber_by_hand() {
    chamber_hand = true;
    applied[Param::chamber] = 0;
}

bool chamber_is_by_hand() {
    return chamber_hand;
}

#endif

void on_print_start([[maybe_unused]] bool from_usb) {
    tower = {};
    chamber_hand = false;
    for (auto &a : applied) {
        a = 0;
    }
#if HAS_CHAMBER_API()
    // Dès le départ : un fichier sans M141 a aussi la cible du préréglage, et le plafond de la recette (F29) ne s'ajoute pas
    if (const int16_t want = from_usb ? chamber_demands().target() : 0; want > 0) {
        buddy::chamber().set_target_temperature(buddy::Temperature(want));
        applied[Param::chamber] = want;
    }
#endif
}

bool awaits_file() {
    static uint32_t since = 0; ///< une seule reprise par démarrage
    const GCodeInfo &info = GCodeInfo::getInstance();
    if (info.is_loaded() || info.has_error() || (od3d_store().od3d_preset_priority.get() == Masks {} && !plate::cold(plate::current()))) {
        return false;
    }
    since = since ? since : ticks_ms() | 1;
    return ticks_diff(ticks_ms(), since) < 20'000;
}

} // namespace od3d::preset_priority
