/// @file
#include "hand_temps_od3d.hpp"

#include <atomic>
#include <common/marlin_vars.hpp>
#include <feature/od3d/filament_memory_od3d.hpp>
#include <gcode_info.hpp>
#include <marlin_server.hpp>
#include <module/planner.h>
#include <module/temperature.h>
#include <tools_mapping.hpp>

namespace od3d::hand_temps {

namespace {

    static_assert(GcodeToolIndex::count <= max_tools && tools_mapping::no_tool == no_tool && min_celsius == EXTRUDE_MINTEMP + 10);

    Follower follower; ///< thread de Marlin

    // Écrites par l'interface et par Marlin
    std::array<std::array<std::atomic<int16_t>, max_tools>, kind_count> hand {};
    std::array<std::atomic<int16_t>, max_tools> rammed {}; ///< follower.rammed, pour l'interface
    std::atomic<bool> changed = false; ///< une température d'impression vient d'être choisie
    std::array<std::atomic<int16_t>, size_t(Shared::count)> shared {};
    std::atomic<bool> bed_changed = false;
    std::atomic<int16_t> later = 0; ///< planned()
    int16_t file_bed = 0; ///< dernier plateau demandé par le fichier ; fil de Marlin

    Temps by_hand_now() {
        Temps t;
        for (uint8_t k = 0; k < kind_count; ++k) {
            std::ranges::copy(hand[k], t[k].begin());
        }
        return t;
    }

    void write(const State &s) {
        follower = s.follower;
        std::ranges::copy(s.follower.rammed, rammed.begin());
        for (uint8_t k = 0; k < kind_count; ++k) {
            std::ranges::copy(s.hand[k], hand[k].begin());
        }
        std::ranges::copy(s.shared, shared.begin());
        changed = bed_changed = false;
        later = file_bed = 0;
    }

    /// Pose la température d'impression de la bobine en place ; jamais sur une buse éteinte (faux : à refaire)
    bool apply(const Temps &temps) {
        const auto nozzle = PhysicalToolIndex::from_raw(0);
        const int16_t want = follower.current(temps), now = thermalManager.degTargetHotend(nozzle);
        if (want > 0 && now > 0 && want != now && !filament_memory::start_heat_by_hand(want)) {
            thermalManager.setTargetHotend(want, nozzle);
        }
        return now > 0;
    }

    bool printing_now() {
        return marlin_vars().print_state == marlin_server::State::Printing;
    }

} // namespace

// ---- Toute tâche ----

int16_t get(Kind kind, uint8_t tool) {
    if (tool >= max_tools) {
        return 0;
    }
    const int16_t chosen = hand[kind][tool];
    return chosen > 0 || kind == print ? chosen : rammed[tool].load();
}

void set(Kind kind, uint8_t tool, int16_t celsius) {
    if (tool < max_tools) {
        hand[kind][tool] = celsius;
        changed = changed || kind == print;
    }
}

int16_t get(Shared which) {
    return shared[size_t(which)];
}

void set(Shared which, int16_t celsius) {
    shared[size_t(which)] = celsius;
    bed_changed = bed_changed || which == Shared::bed;
}

int16_t planned() {
    return later;
}

// ---- Thread de Marlin ----

void on_print_start() {
    State fresh;
    fresh.follower.tool = GCodeInfo::getInstance().get_first_tool().value_or(0); // un fichier sans T : son seul outil
    write(fresh);
}

int16_t for_print(int16_t requested, int16_t base, std::span<const Demand> used) {
    const int16_t out = used.size() < 2 ? follower.on_single(requested, base, by_hand_now())
                                        : follower.on_order(requested, base, planner.max_printed_z > 0, used, by_hand_now());
    std::ranges::copy(follower.rammed, rammed.begin());
    if (follower.file > 0) {
        later = 0; // la chauffe d'impression a commencé
    }
    return out;
}

int16_t bed_for_print(int16_t target) {
    file_bed = target;
    return shared_order(target, get(Shared::bed));
}

int16_t probe_for_print(int16_t target) {
    return planner.max_printed_z > 0 || target < probe_min ? target : shared_order(target, get(Shared::probe));
}

void on_tool_change(VirtualToolIndex slot) {
    const uint8_t tool = printing_now() ? tools_mapping::to_gcode_tool(slot.to_raw()) : no_tool;
    if (tool == no_tool) {
        return;
    }
    follower.on_tool(tool);
    if (const Temps temps = by_hand_now(); temps != Temps {}) {
        apply(temps);
    }
}

bool by_hand(int16_t celsius) {
    if (follower.tool >= max_tools || follower.changing || celsius < min_celsius || !(printing_now() || marlin_server::printer_paused_extended())) {
        return false;
    }
    hand[print][follower.tool] = celsius;
    if (follower.file > 0) {
        return filament_memory::start_heat_by_hand(celsius);
    }
    // Le départ n'a pas encore chauffé la buse pour imprimer ; déjà chaude, une mesure du PA s'en sert
    if (planner.max_printed_z > 0 || !printing_now() || thermalManager.degTargetHotend(PhysicalToolIndex::from_raw(0)) >= min_celsius) {
        return false;
    }
    later = celsius;
    return true;
}

void bed_by_hand(int16_t celsius) {
    if (celsius > 0 && (printing_now() || marlin_server::printer_paused_extended())) {
        shared[size_t(Shared::bed)] = celsius;
    }
}

void step() {
    // En pause, ou buse éteinte (erreur du MMU, minuterie) : à la reprise, qui remet d'abord la consigne d'avant. Du ramming
    // au T : après lui
    if (changed && !follower.changing && printing_now() && apply(by_hand_now())) {
        changed = false;
    }
    if (printing_now() && bed_changed.exchange(false) && thermalManager.degTargetBed() > 0) { // éteint (fin de l'impression) : il le reste
        if (const int16_t want = shared_order(file_bed, get(Shared::bed)); want > 0) {
            thermalManager.setTargetBed(want);
        }
    }
}

State save() {
    State s { follower, by_hand_now() };
    std::ranges::copy(shared, s.shared.begin());
    return s;
}

void restore(const State &state) {
    write(state);
}

} // namespace od3d::hand_temps
