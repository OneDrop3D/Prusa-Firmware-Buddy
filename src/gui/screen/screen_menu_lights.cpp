/// @file
#include "screen_menu_lights.hpp"

#include <img_resources.hpp>

ScreenMenuLights::ScreenMenuLights()
    : ScreenMenuLightsBase {
        _("LIGHTS"),
        &img::settings_16x16,
    } {
    EnableLongHoldScreenAction();
#if HAS_OD3D_UI()
    // OneDrop3D : une icône par ligne, celle des mêmes réglages dans « Écran »
    #if HAS_LEDS()
    Item<MI_LEDS_ENABLE>().SetIconId(&img::bulb_16x16);
    Item<od3d::MI_LED_BAR>().SetIconId(&img::bulb_16x16);
    Item<MI_LCD_BRIGHTNESS>().SetIconId(&img::sun_16x16);
    #endif
    #if HAS_SIDE_LEDS()
    Item<MI_SIDE_LEDS_MAX_BRIGTHNESS>().SetIconId(&img::sun_16x16);
    #endif
    #if HAS_LIGHT_DIMMING()
    Item<MI_LIGHTS_DIMMING_MODE>().SetIconId(&img::bulb_16x16);
    Item<MI_LIGHTS_DIMMED_BRIGHTNESS>().SetIconId(&img::sun_16x16);
    Item<MI_LCD_DIMMING_ENABLE>().SetIconId(&img::display_16x16);
    #endif
#endif
}
