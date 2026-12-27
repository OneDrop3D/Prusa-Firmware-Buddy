/// @file
#include "screen_menu_input_shaper.hpp"

#include <bit>
#include <img_resources.hpp>
#include <option/has_od3d_ui.h>
#include <raii/auto_restore.hpp>

ScreenMenuInputShaper::ScreenMenuInputShaper()
    : ScreenMenuInputShaperBase {
        _("INPUT SHAPER"),
        &img::settings_16x16,
    } {
#if HAS_OD3D_UI()
    #if HAS_INPUT_SHAPER_CALIBRATION()
    Item<MI_IS_CALIB>().SetIconId(&img::calibrate_white_16x16);
    #endif
    Item<MI_IS_X_TYPE>().SetIconId(&img::metrics_16x16);
    Item<MI_IS_X_FREQUENCY>().SetIconId(&img::x_axis_16x16);
    Item<MI_IS_Y_TYPE>().SetIconId(&img::metrics_16x16);
    Item<MI_IS_Y_FREQUENCY>().SetIconId(&img::y_axis_16x16);
    Item<MI_IS_RESTORE_DEFAULTS>().SetIconId(&img::reset_16x16);
#endif
    update_gui();
}

void ScreenMenuInputShaper::update_gui() {
    if (is_updating_gui) {
        return;
    }

    // Also do not allow IS tuning mid-print
    const bool is_editing_enabled = !marlin_client::is_printing();

    AutoRestore _ar(is_updating_gui, true);

    const bool x_enabled = config_store().input_shaper_axis_x_enabled.get();
    const bool y_enabled = config_store().input_shaper_axis_y_enabled.get();

    Item<MI_IS_X_TYPE>().set_enabled(is_editing_enabled && x_enabled);
    Item<MI_IS_X_FREQUENCY>().set_enabled(is_editing_enabled && x_enabled);
    Item<MI_IS_Y_TYPE>().set_enabled(is_editing_enabled && y_enabled);
    Item<MI_IS_Y_FREQUENCY>().set_enabled(is_editing_enabled && y_enabled);
    Item<MI_IS_RESTORE_DEFAULTS>().set_enabled(is_editing_enabled);

    Item<MI_IS_X_TYPE>().set_show_disabled_extension(x_enabled);
    Item<MI_IS_X_FREQUENCY>().set_show_disabled_extension(x_enabled);
    Item<MI_IS_Y_TYPE>().set_show_disabled_extension(y_enabled);
    Item<MI_IS_Y_FREQUENCY>().set_show_disabled_extension(y_enabled);

    if (x_enabled) {
        const auto axis_config = config_store().input_shaper_axis_x_config.get();
        Item<MI_IS_X_TYPE>().update();
        Item<MI_IS_X_FREQUENCY>().set_value(static_cast<int>(axis_config.frequency));
    }

    if (y_enabled) {
        const auto axis_config = config_store().input_shaper_axis_y_config.get();
        Item<MI_IS_Y_TYPE>().update();
        Item<MI_IS_Y_FREQUENCY>().set_value(static_cast<int>(axis_config.frequency));
    }
}

void ScreenMenuInputShaper::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::CHILD_CLICK) {
        switch (std::bit_cast<InputShaperMenuItemChildClickParam>(param)) {

        case InputShaperMenuItemChildClickParam::request_gui_update:
            update_gui();
            break;

        default:
            break;
        }

        return;
    }

    ScreenMenu::windowEvent(sender, event, param);
}
