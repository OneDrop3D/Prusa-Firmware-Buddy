/// @file
#include "chamber_climate_od3d.hpp"
#include "preset_priority_od3d.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <variant>

#include <common/marlin_vars.hpp>
#include <config_store/store_instance.hpp>
#include <feature/chamber/chamber.hpp>
#include <feature/safety_timer/safety_timer.hpp>
#include <filament.hpp>
#include <gcode_info.hpp>
#include <marlin_server.hpp>
#include <option/has_xbuddy_extension.h>
#if HAS_XBUDDY_EXTENSION()
    #include <feature/xbuddy_extension/xbuddy_extension.hpp>
#endif
#include <module/temperature.h>
#include <timing.h>
#include <tool_index.hpp>
#include <feature/od3d/speed_mode_od3d.hpp>
#include <feature/od3d/store_od3d.hpp>

namespace od3d::chamber_climate {

namespace {

    constexpr uint32_t step_interval_ms = 1000;

    // Thread de Marlin seulement
    Cooldown cooldown;
    uint32_t last_step_ms = 0;
    bool print_wants_soft_cooldown = false; ///< une matière de l'impression en cours demande la descente
    int16_t print_bed_target = 0; ///< consigne la plus haute du plateau pendant l'impression
    /// Plafond posé une fois pour cette impression : ensuite la consigne choisie à l'écran est respectée, « Arrêt »
    /// compris (retour du 24/11 : « dans une impression on peut pas gérer la température de la chambre »).
    /// Plusieurs matières : le plus bas de leurs plafonds (IF-23)
    bool print_ceiling_done = false;
    bool print_quiet = false; ///< mode Silencieux pendant l'impression : il est déjà oublié à la fin

    // Lus par l'interface
    std::atomic<bool> stop_requested { false };
    std::atomic<bool> params_changed { false }; ///< réglages de la descente douce, à passer à celle en cours
    std::atomic<bool> status_active { false };
    std::atomic<int16_t> status_target { 0 };
    std::atomic<uint16_t> status_next_s { 0 };
    std::atomic<uint16_t> status_steps_left { 0 };
    std::atomic<int16_t> requested_target { -1 }; ///< cible choisie à l'écran, pas encore posée ; -1 : rien

    /// IMP-303 : les recettes, lues une fois au départ de l'impression puis tenues à jour par les réglages : chaque
    /// seconde d'impression, le fil de Marlin les lit ici sans prendre le verrou des réglages
    std::atomic<uint32_t> print_preset_recipes { 0 };
    std::atomic<uint16_t> print_user_recipes { 0 };
    std::atomic<bool> recipes_changed { false }; ///< par les réglages, à relire par le fil de Marlin

    /// Recette de la matière pendant l'impression (copie des réglages en RAM)
    Recipe recipe_for(const FilamentType &type, bool follow_name = true) {
        if (const auto *preset = std::get_if<PresetFilamentType>(&type)) {
            return recipe_get<uint32_t>(print_preset_recipes, static_cast<uint8_t>(*preset));
        }
        if (const auto *user = std::get_if<UserFilamentType>(&type)) {
            return recipe_get<uint16_t>(print_user_recipes, user->index);
        }
        if (follow_name && type.is_adhoc()) {
            // Filament ad hoc (MMU, OpenPrintTag) : la recette de la matière du même nom (« PLA »)
            const FilamentTypeParameters p = type.parameters();
            return recipe_for(FilamentType::from_name(std::string_view(p.name)), false);
        }
        return Recipe::none;
    }

    /// Une « descente douce » retirée en cours d'impression ne part plus (audit du 22/12, n° 54) : on oublie la demande,
    /// puis chaque matière de l'impression la redit
    void reread_recipes() {
        if (!recipes_changed.exchange(false)) {
            return;
        }
        print_wants_soft_cooldown = false;
        const auto ask = [](const FilamentType &type) {
            if (type) {
                print_wants_soft_cooldown |= has_soft_cooldown(recipe_for(type));
            }
        };
        ask(FilamentType::for_current_tool_heuristic());
        GCodeInfo::getInstance().for_each_used_extruder([&](GcodeToolIndex, VirtualToolIndex tool, const GCodeInfo::ExtruderInfo &) {
            ask(FilamentType::for_tool_heuristic(tool));
        });
    }

    bool any_nozzle_heating() {
        for (const auto tool : PhysicalToolIndex::all()) {
            if (Temperature::degTargetHotend(tool) > 0) {
                return true;
            }
        }
        return false;
    }

    constexpr int16_t part_cooling_bed_max = 90; ///< PLA, PETG ; plus chaud (ABS, ASA, PC : 100 et plus), l'air froid fendrait la pièce
    constexpr float part_cold_c = 45.0f; ///< comme « Retirez la pièce » (screen_printing_od3d.cpp)
    bool part_cooling = false;

    /// Impression finie : les ventilateurs de l'enceinte soufflent, à leur maximum automatique, jusqu'à ce que la pièce se décolle
    void set_part_cooling([[maybe_unused]] bool on) {
#if HAS_XBUDDY_EXTENSION()
        if (on == part_cooling) {
            return;
        }
        part_cooling = on;
        using Fan = buddy::XBuddyExtension::Fan;
        auto &xbe = buddy::xbuddy_extension();
        if (on) {
            xbe.set_fan_target_pwm(xbe.using_filtration_fan_instead_of_cooling_fans() ? Fan::filtration_fan : Fan::cooling_fan_1, xbe.max_cooling_pwm());
        } else { // comme Chamber::reset() : en automatique, quoi qu'on ait réglé entre-temps
            xbe.set_fan_target_pwm(Fan::cooling_fan_1, pwm_auto);
            xbe.set_fan_target_pwm(Fan::filtration_fan, pwm_auto);
        }
#endif
    }

    bool cools_part(int16_t bed) {
        return od3d_store().od3d_part_cooling.get() && !print_quiet && bed > 0 && bed <= part_cooling_bed_max;
    }

    void publish_status(uint32_t now) {
        status_active = cooldown.active();
        status_target = cooldown.target();
        status_next_s = static_cast<uint16_t>(cooldown.ms_to_next_step(now) / 1000);
        status_steps_left = cooldown.steps_left();
    }

    /// Pose une consigne du plateau (setTargetBed la borne aux limites de Prusa) et retient celle qui est en place
    void set_bed(int16_t target) {
        thermalManager.setTargetBed(target);
        cooldown.confirm(thermalManager.degTargetBed());
    }

    /// Pendant l'impression : matières utilisées, consigne du plateau, plafond de la chambre
    void step_printing() {
        print_bed_target = std::max<int16_t>(print_bed_target, thermalManager.degTargetBed());
        print_quiet = speed_mode::quiet;
        reread_recipes();
        if (print_preset_recipes == 0 && print_user_recipes == 0) {
            return; // aucune recette (par défaut) : rien à faire
        }

        const FilamentType type = FilamentType::for_current_tool_heuristic();
        if (!type) {
            return;
        }
        const Recipe recipe = recipe_for(type);
        print_wants_soft_cooldown |= has_soft_cooldown(recipe);

        // Pas pendant une pause (minuteur de sécurité actif) : poser une cible de chambre relancerait les buses
        if (print_ceiling_done || preset_priority::chamber_is_by_hand() || marlin_vars().print_state != marlin_server::State::Printing || buddy::safety_timer().is_active()) {
            return;
        }
        // IF-23 : plusieurs outils (INDX, MMU) : le plus bas des plafonds des outils de l'impression ; un G-code sans
        // liste d'outils : l'outil en cours
        std::optional<uint8_t> max_c;
        bool listed = false;
        GCodeInfo::getInstance().for_each_used_extruder([&](GcodeToolIndex, VirtualToolIndex tool, const GCodeInfo::ExtruderInfo &) {
            listed = true;
            if (const FilamentType t = FilamentType::for_tool_heuristic(tool)) {
                max_c = lower_ceiling(max_c, recipe_for(t), t.parameters().chamber_max_temperature);
            }
        });
        if (!listed) {
            max_c = lower_ceiling(std::nullopt, recipe, type.parameters().chamber_max_temperature);
        }
        auto &chamber = buddy::chamber();
        if (const auto target = ceiling_target(Recipe::ceiling, max_c, chamber.target_temperature().has_value(), chamber.capabilities().cooling)) {
            chamber.set_target_temperature(buddy::Temperature(*target));
            print_ceiling_done = true;
        }
    }

} // namespace

// ---- Recettes et réglages ----

Recipe preset_recipe(uint8_t preset) {
    return recipe_get<uint32_t>(od3d_store().od3d_climate_preset_recipes.get(), preset);
}

void set_preset_recipe(uint8_t preset, Recipe r) {
    od3d_store().od3d_climate_preset_recipes.set(recipe_set<uint32_t>(od3d_store().od3d_climate_preset_recipes.get(), preset, r));
    print_preset_recipes = od3d_store().od3d_climate_preset_recipes.get();
    recipes_changed = true;
}

Recipe user_recipe(uint8_t index) {
    return recipe_get<uint16_t>(od3d_store().od3d_climate_user_recipes.get(), index);
}

void set_user_recipe(uint8_t index, Recipe r) {
    od3d_store().od3d_climate_user_recipes.set(recipe_set<uint16_t>(od3d_store().od3d_climate_user_recipes.get(), index, r));
    print_user_recipes = od3d_store().od3d_climate_user_recipes.get();
    recipes_changed = true;
}

CooldownParams params() {
    return CooldownParams {
        .step_c = od3d_store().od3d_cooldown_step.get(),
        .interval_min = od3d_store().od3d_cooldown_interval.get(),
        .floor_c = od3d_store().od3d_cooldown_floor.get(),
    }
        .clamped();
}

void set_params(const CooldownParams &p) {
    const CooldownParams c = p.clamped();
    od3d_store().od3d_cooldown_step.set(c.step_c);
    od3d_store().od3d_cooldown_interval.set(c.interval_min);
    od3d_store().od3d_cooldown_floor.set(c.floor_c);
    params_changed = true;
}

// ---- Thread de Marlin ----

void step() {
    // Cible choisie à l'écran : posée dès ce tour, avant la limite d'une fois par seconde (comme un M141 S, sans attente)
    if (const int16_t wanted = requested_target.exchange(-1); wanted >= 0) {
        auto &chamber = buddy::chamber();
        if (chamber.capabilities().temperature_control_at_this_moment()) {
            chamber.set_target_temperature(wanted > 0 ? std::optional(buddy::Temperature(wanted)) : std::nullopt);
            if (marlin_server::is_printing()) {
                preset_priority::chamber_by_hand(); // ni le plafond ni un préréglage ne la changent ensuite
            }
        }
    }

    const uint32_t now = ticks_ms();
    if (ticks_diff(now, last_step_ms) < int32_t(step_interval_ms)) {
        return;
    }
    last_step_ms = now;

    if (marlin_server::is_printing()) {
        step_printing();
    }

    if (part_cooling && (thermalManager.degBed() <= part_cold_c || thermalManager.degTargetBed() > 0 || any_nozzle_heating() || !od3d_store().od3d_part_cooling.get())) {
        set_part_cooling(false);
    }

    if (stop_requested.exchange(false) && cooldown.active()) {
        cooldown.stop();
        thermalManager.setTargetBed(0); // arrêt demandé : refroidissement normal
    }

    if (params_changed.exchange(false)) {
        cooldown.set_params(params());
    }

    const Cooldown::Step s = cooldown.step({
        .now_ms = now,
        .bed_current = thermalManager.degBed(),
        .bed_target = thermalManager.degTargetBed(),
        .nozzle_heating = any_nozzle_heating() || buddy::safety_timer().is_active(),
    });
    switch (s.action) {
    case Cooldown::Action::none:
    case Cooldown::Action::abort:
        break;
    case Cooldown::Action::set_target:
        set_bed(s.target);
        break;
    case Cooldown::Action::finish:
        thermalManager.setTargetBed(0);
        break;
    }
    publish_status(now);
}

void on_print_start() {
    print_preset_recipes = od3d_store().od3d_climate_preset_recipes.get(); // IMP-303 : une lecture par impression
    print_user_recipes = od3d_store().od3d_climate_user_recipes.get();
    set_part_cooling(false);
    cooldown.stop(); // la consigne en place reste : l'impression pose la sienne, sans attendre
    stop_requested = false;
    print_wants_soft_cooldown = false;
    recipes_changed = false;
    print_bed_target = 0;
    print_ceiling_done = false;
    publish_status(ticks_ms());
}

State save() {
    return { print_ceiling_done || preset_priority::chamber_is_by_hand(), print_wants_soft_cooldown };
}

void on_power_resume(const State &state) {
    on_print_start(); // les recettes, oubliées par le redémarrage
    print_ceiling_done = state.ceiling_done;
    print_wants_soft_cooldown = state.soft_cooldown;
}

bool part_cooling_ahead() {
    return !print_wants_soft_cooldown && cools_part(print_bed_target);
}

void on_print_finished() {
    reread_recipes(); // retirée dans la dernière seconde
    const bool wanted = print_wants_soft_cooldown;
    const int16_t bed = print_bed_target;
    print_wants_soft_cooldown = false;
    print_bed_target = 0;
    if (any_nozzle_heating()) {
        return;
    }
    if (!wanted) {
        set_part_cooling(cools_part(bed));
        return;
    }
    if (const auto first = cooldown.start(params(), bed, thermalManager.degBed(), ticks_ms())) {
        set_bed(*first);
    }
    publish_status(ticks_ms());
}

bool start_now() {
    if (marlin_server::is_printing() || any_nozzle_heating()) {
        return false;
    }
    const float current = thermalManager.degBed();
    const auto first = cooldown.start(params(), static_cast<int16_t>(current), current, ticks_ms());
    if (first) {
        set_bed(*first);
    }
    publish_status(ticks_ms());
    return first.has_value();
}

// ---- Tous threads ----

void request_stop() {
    stop_requested = true;
}

void request_target(float celsius) {
    requested_target = int16_t(std::clamp<long>(std::lround(celsius), 0, 255));
}

bool active() {
    return status_active;
}

Status status() {
    return Status {
        .active = status_active,
        .target = status_target,
        .next_step_s = status_next_s,
        .steps_left = status_steps_left,
        .floor_c = params().floor_c,
    };
}

} // namespace od3d::chamber_climate
