
#include "config_features.h"
#include "../../../lib/Marlin/Marlin/src/feature/prusa/MMU2/mmu2_mk4.h"
#include "M70X.hpp"

#include <feature/filament_sensor/filament_sensors_handler.hpp>
#include <feature/od3d/load_cancel_od3d.hpp> // OneDrop3D (T95)
#include <marlin_server.hpp>

#include <option/has_mmu2.h>
#include <option/has_anfc_for_multiple_tools.h>

/**
 * @brief load filament to MMU
 *
 * @param data slot index
 */
void filament_gcodes::mmu_load(uint8_t data) {
    // OneDrop3D (T95) : « Annuler » arrête le préchargement (le MMU recule le filament) ; « Précharger tout » annulé :
    // les emplacements qui restent ne bougent pas
    const od3d::load_cancel::Scope cancel(!marlin_server::is_printing(), od3d::load_cancel::Kind::preload);
    if (cancel.runs() && MMU2::mmu2.load_filament(data)) {
        od3d::load_cancel::instance.preload_finished();
    }
}

void filament_gcodes::mmu_load_test(VirtualToolIndex slot) {
    MMU2::mmu2.loading_test(slot.to_raw());
}

/**
 * @brief eject filament from mmu
 *
 * @param data slot index
 */
void filament_gcodes::mmu_eject(uint8_t data) {
    const od3d::load_cancel::Scope cancel(!marlin_server::is_printing(), od3d::load_cancel::Kind::error_only); // OneDrop3D (19/12)
    MMU2::mmu2.eject_filament(data, false); //@@TODO tune "recover" parameter
}

/**
 * @brief cut filament with mmu
 *
 * @param data slot index
 */
void filament_gcodes::mmu_cut(uint8_t data) {
    const od3d::load_cancel::Scope cancel(!marlin_server::is_printing(), od3d::load_cancel::Kind::error_only); // OneDrop3D (19/12)
    MMU2::mmu2.cut_filament(data);
}

/**
 * @brief do mmu reset
 *
 */
void filament_gcodes::mmu_reset(uint8_t level) {
    MMU2::mmu2.Reset(MMU2::MMU2::ResetForm(level));
}

// OneDrop3D (audit du 22/12, n° 21) : la matière de l'emplacement 1 effacée par mmu_off, rendue par mmu_on. En mémoire
// seulement : après un redémarrage, l'emplacement reste vide
namespace {
FilamentType cleared_type;
FilamentTypeParameters cleared_parameters;
} // namespace

/**
 * @brief turn mmu on
 *
 */
void filament_gcodes::mmu_on() {
    config_store().mmu2_enabled.set(true);

#if HAS_ANFC() && !HAS_ANFC_FOR_MULTIPLE_TOOLS()
    // Remove link to a NFC Tag
    for (const VirtualToolIndex tool : VirtualToolIndex::all()) {
        FilamentType { AdHocFilamentType { tool } }.modify_parameters([](FilamentTypeParameters &p) {
            p.openprinttag_uid_hash = buddy::openprinttag::ToolTag::no_tag_hash;
        });
    }
#endif

    // Seulement si rien n'a été chargé ni déclaré depuis : la matière « d'avant » de Prusa est encore celle-là, nom et
    // couleur compris (un filament ad hoc garde le même type quand sa couleur change)
    const VirtualToolIndex first = VirtualToolIndex::from_raw(0);
    if (const FilamentType previous = config_store().get_previous_filament_type(first); previous && previous == cleared_type
        && previous.parameters().name == cleared_parameters.name && previous.parameters().color == cleared_parameters.color) {
        config_store().set_filament_type(first, previous);
    }
    cleared_type = {};

    MMU2::mmu2.Start();

    // To ensure SideFS (MMU's FS) is properly set up in FS handler
    // logical_sensor_states_ has to update with logical filament sensors already reconfigured and enabled
    FSensors_instance().request_enable_state_update();
}

/**
 * @brief turn mmu off
 *
 */
void filament_gcodes::mmu_off() {
    const bool was_on = config_store().mmu2_enabled.get();
    config_store().mmu2_enabled.set(false);

    // MMU uses config_store.filament_type to store what's preloaded in the MMU
    // When we turn the MMU off, it should now actually store what's in the nozzle.
    // If there is nothing in the nozzle, clear the setting.
    // BFW-5199
    if (!FSensors_instance().has_filament_surely(LogicalFilamentSensor::extruder)) {
        const VirtualToolIndex first = VirtualToolIndex::from_raw(0);
        if (const FilamentType type = config_store().get_filament_type(first); was_on && type) {
            cleared_type = type;
            cleared_parameters = type.parameters();
        }
        config_store().set_filament_type(first, {});
    }

    MMU2::mmu2.Stop();

    // Update logical FS states
    FSensors_instance().request_enable_state_update();
}
