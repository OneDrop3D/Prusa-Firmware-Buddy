/// @file
#pragma once

#include "MItem_tools.hpp"
#include <basic_screen_menu.hpp>
#include <option/has_leds.h>
#include <option/has_side_leds.h>
#include <option/has_light_dimming.h>
#include <option/has_toolchanger.h>
#include <option/has_mmu2.h>
#include <option/has_nozzle_thermal_compensation.h>
#include <option/has_od3d_ui.h>
#if HAS_OD3D_UI()
    #include <gui/od3d/menu_items_od3d.hpp> // OneDrop3D
    #include <gui/od3d/menu_od3d.hpp> // MI_SECTION
#endif

using ScreenMenuLightsBase = BasicScreenMenu<
#if HAS_LEDS()
#if HAS_OD3D_UI()
    od3d::MI_SECTION<N_("Status bar")>, // OneDrop3D : REG-6, plus de 6 lignes
#endif
    MI_LEDS_ENABLE,
    #if HAS_OD3D_UI()
    od3d::MI_LED_BAR, // OneDrop3D
    #endif
#endif
#if HAS_OD3D_UI()
    od3d::MI_SECTION<N_("Chamber")>,
#endif
#if HAS_TOOLCHANGER()
    MI_TOOL_LEDS_ENABLE,
#endif
#if HAS_SIDE_LEDS()
    MI_SIDE_LEDS_MAX_BRIGTHNESS,
#endif
#if HAS_LIGHT_DIMMING()
    MI_LIGHTS_DIMMING_MODE,
    MI_LIGHTS_DIMMED_BRIGHTNESS,
#endif
#if HAS_OD3D_UI()
    od3d::MI_SECTION<N_("Screen")>,
#endif
#if HAS_LEDS()
    MI_LCD_BRIGHTNESS,
#endif
#if HAS_LIGHT_DIMMING()
    MI_LCD_DIMMING_ENABLE,
#endif
    MI_ALWAYS_HIDDEN>;

class ScreenMenuLights final : public ScreenMenuLightsBase {
public:
    ScreenMenuLights();
};
