#include "menu_items_chamber.hpp"

#include <cinttypes>
#include <feature/chamber/chamber.hpp>
#include <feature/od3d/chamber_climate_od3d.hpp>
#include <img_resources.hpp>
#include <marlin/Configuration.h>
#include <marlin_client.hpp>
#include <numeric_input_config_common.hpp>
#include <gui/menu_item/menu_item_utils.hpp>
#include <option/has_od3d_ui.h>

using namespace buddy;

// MI_CHAMBER_TARGET_TEMP
// ============================================
MI_CHAMBER_TARGET_TEMP::MI_CHAMBER_TARGET_TEMP(const char *label)
    : WiSpin(0, numeric_input_config::chamber_temp_with_off(), _(label), &img::enclosure_16x16) //
{
    set_is_hidden(!chamber().capabilities().temperature_control_generally());
}

void MI_CHAMBER_TARGET_TEMP::OnClick() {
    // OneDrop3D : posée au prochain tour de Marlin, même pendant une attente (un M141 en file attendait sa fin)
    od3d::chamber_climate::request_target(value_opt().value_or(0));
}

void MI_CHAMBER_TARGET_TEMP::Loop() {
    if (is_edited()) {
        return;
    }

    const bool temp_ctrl = chamber().capabilities().temperature_control_at_this_moment();
    const auto new_val = chamber().effective_target_temperature();

    loop_gcode_inject_menu_item(*this,
        {
            .update_enabled = true,
            .update_icon = true,
            .enabled = temp_ctrl,
#if HAS_OD3D_UI()
            .icon = &img::enclosure_16x16, // OneDrop3D
#endif
        });

    set_value(new_val);
}

// MI_CHAMBER_TEMP
// ============================================
MI_CHAMBER_TEMP::MI_CHAMBER_TEMP(const char *label)
    : MenuItemAutoUpdatingLabel(_(label), standard_print_format::temp_c,
        [](auto) -> float { return chamber().current_temperature().value_or(NAN); }) //
{
    set_is_hidden(!chamber().capabilities().temperature_reporting);
}
