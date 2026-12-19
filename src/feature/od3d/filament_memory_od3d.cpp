/// @file
#include "filament_memory_od3d.hpp"
#include "filament_memory_math_od3d.hpp"

#include <atomic>
#include <ctime>

#include <config_store/store_instance.hpp>
#include <feature/filament_sensor/filament_sensors_handler.hpp>
#include <feature/prusa/MMU2/mmu2_mk4.h>
#include <filament.hpp>
#include <marlin_server.hpp>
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
    float short_purge_left = -1; ///< ce qu'il reste à extruder de la purge raccourcie ; < 0 : pas de purge raccourcie
}

void on_print_start(bool from_file_start) {
    print_start_tool_change = from_file_start;
    short_purge_left = -1; // une purge raccourcie d'une impression arrêtée ne passe pas à la suivante
}

bool print_start_tool_change_pending() {
    return print_start_tool_change;
}

bool take_print_start_tool_change() {
    return print_start_tool_change.exchange(false);
}

void start_short_purge() {
    short_purge_left = short_purge_mm;
}

float short_purge_part(bool xy, float de, float y_to) {
    if (short_purge_left < 0) {
        return 1;
    }
    if (y_to >= 0) {
        short_purge_left = -1; // sortie de la bande de purge, devant le plateau : l'impression commence
        return 1;
    }
    // Désamorçage et « load to the nozzle » (sans trajet), rétractions : tels quels
    return xy && de > 0 ? purge_clip(de, short_purge_left) : 1;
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
