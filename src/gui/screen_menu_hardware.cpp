/// @file
#include "screen_menu_hardware.hpp"

#include "ScreenHandler.hpp"
#include <img_resources.hpp>
#include <lang/i18n.h>

ScreenMenuHardware::ScreenMenuHardware()
    : ScreenMenuHardwareBase {
        _("HARDWARE"),
        &img::settings_16x16,
    } {
#if HAS_OD3D_UI() // OneDrop3D : une icône par ligne
    Item<MI_TOOLHEAD_SETTINGS>().SetIconId(&img::nozzle_16x16);
    #if HAS_EXTENDED_PRINTER_TYPE()
    Item<MI_EXTENDED_PRINTER_TYPE>().SetIconId(&img::enclosure_16x16);
    #endif
    #if HAS_PRINTER_VARIANT()
    Item<MI_PRINTER_VARIANT>().SetIconId(&img::enclosure_16x16);
    #endif
    #if HAS_15GT_BELTS()
    Item<MI_BELTS_15GT>().SetIconId(&img::belt_16x16);
    #endif
    #if HAS_EXPANSION_JOINTS_GEN_2()
    Item<MI_EXPANSION_JOINTS_GEN_2>().SetIconId(&img::heatbed_16x16);
    #endif
    #if HAS_MMU2()
    Item<MI_HW_MMU>().SetIconId(&img::width_16x16);
    #endif
    #if HAS_CHAMBER_VENTS()
    Item<MI_SWITCH_VENT_MECHANISM>().SetIconId(&img::vent_16x16);
    #endif
    #if HAS_SWITCHABLE_HOMING_CALIBRATION()
    Item<MI_AUTO_PRECISE_HOMING_CALIBRATION>().SetIconId(&img::home_shape_16x16);
    #endif
    #if HAS_NOZZLE_CLEANER_LITE()
    Item<MI_NOZZLE_CLEANER_LITE>().SetIconId(&img::brush_16x16);
    #endif
#endif
}

void ScreenMenuHardware::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    // OneDrop3D (NAV-9) : l'appui long revient, comme partout (STYLE.md § 7) ; les réglages expérimentaux s'ouvrent par
    // l'appui long de l'onglet Réglages
    ScreenMenu::windowEvent(sender, event, param);
}
