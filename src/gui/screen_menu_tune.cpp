/**
 * @file screen_menu_tune.cpp
 */

#include "screen_menu_tune.hpp"
#include "marlin_client.hpp"
#include "marlin_server.hpp"
#include "utility_extensions.hpp"
#include <option/has_mmu2.h>
#include <feature/cancel_object/cancel_object.hpp>

#if XL_ENCLOSURE_SUPPORT()
    #include "xl_enclosure.hpp"
#endif

ScreenMenuTune::ScreenMenuTune()
    : ScreenMenuTune__(_(label)) {
    ScreenMenuTune__::ClrMenuTimeoutClose();

#if HAS_OD3D_UI() // OneDrop3D : une icône par ligne, la même que dans Réglages
    #if HAS_CANCEL_OBJECT()
    Item<MI_CO_CANCEL_OBJECT>().SetIconId(&img::cancel_16x16);
    #endif
    Item<MI_NOZZLE_TARGET_TEMP>().SetIconId(&img::nozzle_16x16);
    Item<MI_HEATBED>().SetIconId(&img::heatbed_16x16);
    #if XBUDDY_EXTENSION_VARIANT_IS_STANDARD()
    Item<MI_XBUDDY_EXTENSION_COOLING_FANS>().SetIconId(&img::turbine_16x16);
    #endif
    Item<MI_PRINTFAN>().SetIconId(&img::fan_16x16);
    #if HAS_LOADCELL()
    Item<MI_LIVE_ADJUST_Z>().SetIconId(&img::height_16x16);
    #endif
    Item<MI_FLOW_FACTOR>().SetIconId(&img::speed_16x16);
    #if EXTRUDERS > 1
    Item<MI_FLOW_FACTORS>().SetIconId(&img::speed_16x16);
    #endif
    Item<MI_INPUT_SHAPER>().SetLabel(_("Ringing on prints")); // le nom de la page, comme dans « Autres calibrations »
    Item<MI_INPUT_SHAPER>().SetIconId(&img::metrics_16x16);
    #if HAS_MMU2()
    Item<MI_MMU_CUTTER>().SetIconId(&img::cutter_16x16);
    Item<MI_MMU_INVOKE_MAINTENANCE>().SetIconId(&img::finda_16x16);
    #endif
    Item<MI_USER_INTERFACE>().SetIconId(&img::display_16x16);
    #if HAS_LIGHTS_MENU()
    Item<MI_LIGHTS>().SetIconId(&img::bulb_16x16);
    #endif
    Item<MI_NETWORK>().SetIconId(&img::lan_16x16);
    Item<MI_LANG_AND_TIME>().SetIconId(&img::language_16x16);
    Item<MI_INFO>().SetIconId(&img::info_16x16);
    Item<MI_MESSAGES>().SetIconId(&img::question_16x16);
#endif

#if HAS_MMU2()
    // Do not allow disabling filament sensor
    if (config_store().mmu2_enabled.get()) {
    #if HAS_FILAMENT_SENSORS_MENU()
        Item<MI_FILAMENT_SENSORS>().hide();
    #else
        Item<MI_FILAMENT_SENSOR>().hide();
    #endif
    }
#endif

#if EXTRUDERS > 1
    // Per-tool flow factors make sense only when there is more than one tool to choose from
    if (VirtualToolIndex::single_enabled_tool().has_value()) {
        Item<MI_FLOW_FACTORS>().hide();
    }
#endif
}

void ScreenMenuTune::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP: {
#if XL_ENCLOSURE_SUPPORT()
        /* Once is Enclosure enabled in menu with ON/OFF switch (MI_ENCLOSURE_ENABLED), it tests the fan and if it passes, Enclosure is declared Active */
        /* If the test passes, MI_ENCLOSURE_ENABLE is swapped with MI_ENCLOSURE and enclosure settings can be accessed */
        /* This hides enclosure settings for Users without enclosure */

        if (xl_enclosure.is_active() && Item<MI_ENCLOSURE>().IsHidden()) {
            SwapVisibility<MI_ENCLOSURE, MI_ENCLOSURE_ENABLE>();
        } else if (!xl_enclosure.is_active() && Item<MI_ENCLOSURE_ENABLE>().IsHidden()) {
            SwapVisibility<MI_ENCLOSURE_ENABLE, MI_ENCLOSURE>();
        }
#endif

#if HAS_CANCEL_OBJECT()
        // Enable cancel object menu
        Item<MI_CO_CANCEL_OBJECT>().set_enabled(buddy::cancel_object().object_count() > 0);
#endif
        break;
    }

    default:
        break;
    }
    ScreenMenu::windowEvent(sender, event, param);
}
