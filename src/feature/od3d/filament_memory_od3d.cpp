/// @file
#include "filament_memory_od3d.hpp"
#include "filament_memory_math_od3d.hpp"

#include <atomic>
#include <ctime>

#include <config_store/store_instance.hpp>
#include <feature/filament_sensor/filament_sensors_handler.hpp>
#include <feature/prusa/MMU2/mmu2_mk4.h>
#include <filament.hpp>
#include <gcode/queue.h>
#include <gcode_info.hpp>
#include <marlin_server.hpp>
#include <module/planner.h>
#include <module/temperature.h>
#include <feature/nozzle_thermal_compensation/nozzle_thermal_compensation.hpp>
#include <feature/od3d/pa_od3d.hpp>
#include <feature/od3d/preset_priority_od3d.hpp>
#include <timing.h>
#include <tool_index.hpp>

namespace od3d::filament_memory {

namespace {

    static_assert(slots == VirtualToolIndex::count);

    constexpr uint32_t step_interval_ms = 250;

    // Fil de Marlin seulement (step)
    uint32_t last_step_ms = 0;
    std::optional<uint32_t> active_since_ms; ///< le MMU répond depuis (rien : il ne répond pas)
    uint8_t steady_slot = no_slot; ///< emplacement sûr au passage précédent
    uint32_t steady_since_ms = 0; ///< il n'a pas changé, sans commande du MMU, depuis
    bool decided = false; ///< décision du démarrage prise pour cette connexion du MMU

    bool extruder_sees_filament() {
        return FSensors_instance().has_filament_surely(LogicalFilamentSensor::extruder);
    }

    /// Matière de l'emplacement (vide sans emplacement)
    FilamentTypeParameters::Name material_of(uint8_t slot) {
        return slot < slots ? FilamentType::for_tool(VirtualToolIndex::from_raw(slot)).parameters().name : FilamentTypeParameters::Name {};
    }

    uint32_t now() {
        const time_t t = time(nullptr);
        return t > 1'600'000'000 ? uint32_t(t) : 0; // heure pas encore reçue : inconnue
    }

} // namespace

static NozzleView nozzle_view() {
    const auto tool = VirtualToolIndex::currently_selected_opt();
    const FilamentSensorState head = FSensors_instance().sensor_state(LogicalFilamentSensor::extruder);
    return {
        .mmu_configured = config_store().mmu2_enabled.get(),
        .mmu_active = MMU2::mmu2.Enabled(),
        .prusa_slot = tool ? tool->to_raw() : no_slot,
        .changing_slot = MMU2::mmu2.get_tool_change_tool(),
        .finda = MMU2::mmu2.FindaDetectsFilament(),
        .extruder = head == FilamentSensorState::HasFilament ? Sensor::has : (head == FilamentSensorState::NoFilament ? Sensor::none : Sensor::unknown),
    };
}

std::optional<uint8_t> loaded_slot() {
    return nozzle_slot(nozzle_view());
}

bool extruder_empty() {
    return surely_empty(nozzle_view());
}

std::optional<uint8_t> slot_to_unload() {
    return unload_slot(loaded_slot(), MMU2::mmu2.SelectorSlot(), [](uint8_t s) { return !material_of(s).empty(); });
}

std::optional<uint8_t> unload_tool(uint8_t asked) {
    if (!MMU2::mmu2.Enabled()) {
        return asked;
    }
    if (const auto slot = slot_to_unload()) {
        return slot;
    }
    if (!MMU2::mmu2.FindaDetectsFilament() && !extruder_sees_filament()) {
        return asked; // rien à faire fondre : comme Prusa
    }
    return std::nullopt;
}

uint8_t single_tool_slot(const char *file_material) {
    if (!MMU2::mmu2.Enabled()) {
        return 0; // MMU absent ou qui ne répond pas : l'outil unique de Prusa
    }
    return single_tool_choice(loaded_slot(), [&](uint8_t s) {
        return material_fits(file_material, material_of(s).data());
    });
}

namespace {
    std::atomic<bool> print_start_tool_change = false;
    std::atomic<bool> start_running = false; ///< pris, pas encore fini
    StartPurge start_purge; ///< fil de Marlin
    StartHeat heat; ///< fil de Marlin

    /// Ce que fera le premier T du fichier ; son outil pas connu : comme s'il gardait le filament, rien ne change
    StartLoad first_load() {
        const auto tool = GCodeInfo::getInstance().get_first_tool();
        const auto slot = tool && *tool < GcodeToolIndex::count ? stdext::get_optional<VirtualToolIndex>(GcodeToolIndex::from_raw(*tool).to_virtual()) : std::nullopt;
        const NozzleView v = nozzle_view();
        if (!slot || !v.mmu_active) {
            return StartLoad::keep;
        }
        if (surely_empty(v)) {
            return StartLoad::load;
        }
        // Capteur de la tête coupé ou en panne : la buse n'est pas sûrement vide, l'ordre du fichier est gardé
        const StartLoad load = start_load(slot->to_raw(), v.prusa_slot, v.changing_slot, v.finda, v.extruder == Sensor::has);
        return load == StartLoad::load ? StartLoad::keep : load;
    }
} // namespace

void on_print_start(bool from_file_start) {
    print_start_tool_change = from_file_start;
    start_purge = {}; // celle d'une impression arrêtée ne passe pas à la suivante
    heat = {};
    start_running = false;
}

bool print_start_tool_change_pending() {
    return print_start_tool_change;
}

bool take_print_start_tool_change() {
    // Encore vrai : un choc l'a interrompu, le fichier le relit
    const bool taken = print_start_tool_change.exchange(false) || start_running;
    start_running = taken;
    return taken;
}

void print_start_tool_change_done() {
    start_running = false;
}

void start_short_purge() {
    start_purge = { .owed = start_load_mm, .left = short_purge_mm };
}

void forget_start_purge() {
    start_purge = {};
}

float start_purge_e(bool xy, bool e_only, float de, float y_to) {
    return start_purge.extrude(xy, e_only, de, y_to);
}

StartHeat::Order start_heat(int16_t target, bool trusted) {
    if (!(print_start_tool_change || start_running) || !marlin_server::is_printing() || !(trusted || queue.od3d_from_file())) {
        return { target, true };
    }
    // Filament reculé après une mesure du PA : M109 le remet, buse chaude ; jamais après le T, dans un autre filament
    return heat.on_order(target, pa::start_retracted() ? StartLoad::keep : first_load(), unload_celsius());
}

bool start_keeps() {
    return first_load() == StartLoad::keep;
}

StartState save_start() {
    return { heat, print_start_tool_change || start_running };
}

void restore_start(const StartState &state) {
    heat = state.heat;
    print_start_tool_change = state.pending;
}

bool start_heat_by_hand(int16_t celsius) {
    if (!heat.wanted) {
        return false;
    }
    heat.wanted = celsius;
    if (!heat.held) {
        thermalManager.setTargetHotend(celsius, PhysicalToolIndex::from_raw(0));
    }
    return true;
}

void start_heat_release() {
    if (heat.wanted && !marlin_server::is_printing()) {
        heat = {}; // impression arrêtée avant son premier T : un mouvement à la main ne rallume rien
    }
    heat.held = false;
    // Buse éteinte entre-temps (erreur, minuterie) : elle ne se rallume pas ici
    if (heat.wanted && thermalManager.degTargetHotend(PhysicalToolIndex::from_raw(0)) > 0) {
        thermalManager.setTargetHotend(heat.wanted, PhysicalToolIndex::from_raw(0));
    }
}

void start_heat_wait() { // après start_heat_release()
    if (std::exchange(heat, {}).wanted && !planner.draining()) {
        std::ignore = thermalManager.wait_for_hotend(PhysicalToolIndex::from_raw(0), { .no_wait_for_cooling = true });
    }
}

bool heat_while_probing() {
    if (!print_start_tool_change_pending() || !marlin_server::is_printing() || !queue.od3d_from_file() || !buddy::nozzle_thermal_compensation::is_enabled()
        || first_load() != StartLoad::load) {
        return false;
    }
    const auto file = GCodeInfo::getInstance().get_hotend_preheat_temp();
    const int16_t target = file ? preset_priority::nozzle_for_print(int16_t(*file)) : 0;
    if (target <= thermalManager.degTargetHotend(PhysicalToolIndex::from_raw(0))) {
        return false;
    }
    thermalManager.setTargetHotend(target, PhysicalToolIndex::from_raw(0));
    return true;
}

int16_t unload_celsius() {
    const auto slot = slot_to_unload();
    return slot ? int16_t(FilamentType::for_tool(VirtualToolIndex::from_raw(*slot)).parameters().nozzle_temperature) : int16_t(0);
}

void step() {
    const uint32_t now_ms = ticks_ms();
    if (ticks_diff(now_ms, last_step_ms) < int32_t(step_interval_ms)) {
        return;
    }
    last_step_ms = now_ms;

    MMU2::MMU2 &mmu = MMU2::mmu2;
    if (mmu.State() != MMU2::xState::Active) {
        // Démarrage, redémarrage, erreur de communication ou MMU coupé : rien n'est écrit, la décision attend le MMU
        active_since_ms.reset();
        decided = false;
        return;
    }
    if (!active_since_ms) {
        active_since_ms = now_ms;
    }
    const bool command = mmu.commandInProgressManager.isCommandInProgress();
    const uint8_t prusa_slot = mmu.get_current_tool();
    const Record stored = config_store().od3d_loaded_filament.get();

    if (!decided) {
        if (prusa_slot >= slots) {
            // MMU2::Start a tout oublié : filament retrouvé seulement si les capteurs et le MMU sont d'accord
            const BootView view {
                .stored = stored,
                .material_matches = make_record(stored, stored.slot, material_of(stored.slot).data(), stored.time) == stored,
                .finda = mmu.FindaDetectsFilament(),
                .extruder = extruder_sees_filament(),
                .selector = mmu.SelectorSlot(),
                .mmu_busy = command || mmu.MMUCurrentErrorCode() != ErrorCode::OK,
                .active_ms = uint32_t(ticks_diff(now_ms, *active_since_ms)),
            };
            switch (boot_decision(view)) {
            case Boot::wait:
                return;
            case Boot::restore:
                mmu.RestoreLoadedTool(stored.slot);
                break;
            case Boot::forget:
                break;
            }
        }
        decided = true; // sinon : Prusa connaît déjà l'emplacement (seule la communication a repris)
        return;
    }

    // Seulement l'emplacement sûr : après un changement d'outil interrompu (arrêt de l'impression), Prusa garde l'ancien
    const uint8_t certain = certain_slot(prusa_slot, mmu.get_tool_change_tool());
    if (command || certain != steady_slot) {
        steady_slot = certain;
        steady_since_ms = now_ms;
    }
    if (const auto keep = slot_to_keep(command, marlin_server::is_printing(), certain, uint32_t(ticks_diff(now_ms, steady_since_ms)))) {
        if (const auto next = record_update(stored, *keep, material_of(*keep).data(), now())) {
            config_store().od3d_loaded_filament.set(*next);
        }
    }
}

} // namespace od3d::filament_memory
