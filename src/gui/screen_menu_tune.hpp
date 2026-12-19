/**
 * @file screen_menu_tune.hpp
 */
#pragma once

#include "screen_menu.hpp"
#include "MItem_print.hpp"
#include "MItem_tools.hpp"
#include <gui/menu_item/menu_item_extensions/with_icon.hpp>
#include "MItem_menus.hpp"
#include "MItem_mmu.hpp"
#include <device/board.h>
#include "config_features.h"
#include <option/has_crash_detection.h>
#include <option/has_emergency_stop.h>
#include <option/has_chamber_api.h>
#include <option/has_loadcell.h>
#include <option/has_power_panic.h>
#include <option/has_toolchanger.h>
#include <option/has_mmu2.h>
#include <option/xbuddy_extension_variant.h>
#include <option/has_chamber_filtration_api.h>
#include <option/has_indx.h>
#include <option/has_wastebin_counter.h>
#include <option/has_lights_menu.h>
#include <device/board.h>
#include <gui/screen/screen_m600.hpp>

#if XL_ENCLOSURE_SUPPORT()
    #include "MItem_enclosure.hpp"
#endif
#if HAS_CHAMBER_API()
    #include <gui/menu_item/specific/menu_items_chamber.hpp>
#endif
#if XBUDDY_EXTENSION_VARIANT_IS_STANDARD()
    #include <gui/menu_item/specific/menu_items_xbuddy_extension.hpp>
#endif

#include <option/has_cancel_object.h>
#if HAS_CANCEL_OBJECT()
    #include <gui/screen/screen_cancel_objects.hpp>
#endif
#include <gui/od3d/menu_items_od3d.hpp> // OneDrop3D : Vitesse (modes)

/*****************************************************************************/
// parent alias
using ScreenMenuTune__ = ScreenMenu<EFooter::On, MI_RETURN,
#if !HAS_LOADCELL()
    MI_LIVE_ADJUST_Z, // position without loadcell
#endif
    MI_M600,
#if HAS_MMU2()
    od3d::MI_SPOOL_REMAP, // OneDrop3D (17/12) : la bobine d'un outil, pendant la chauffe
#endif
#if HAS_WASTEBIN_COUNTER()
    MI_WASTEBIN,
#endif

#if HAS_CANCEL_OBJECT()
    MI_CO_CANCEL_OBJECT,
#endif
    od3d::MI_SPEED_MODES, // OneDrop3D (retour du 26/11) : modes de vitesse, puis MI_SPEED à la main (10 à 300 %)
    MI_NOZZLE_TARGET_TEMP,
#if HAS_MMU2()
    od3d::MI_SPOOL_TEMPERATURES, // OneDrop3D (19/12) : impression et ramming de chaque bobine, gardés jusqu'à la fin
#endif
    MI_HEATBED,
#if HAS_CHAMBER_API()
    // OneDrop3D : la chambre avec la buse et le plateau, plus seulement dans « Température & ventilateurs » (retour du
    // 24/11 : « dans une impression on peut pas géérer la température de la chambre ») ; M141, comme ce sous-menu
    MI_CHAMBER_TARGET_TEMP,
#endif
#if XBUDDY_EXTENSION_VARIANT_IS_STANDARD()
    MI_XBUDDY_EXTENSION_COOLING_FANS, // la consigne de chambre n'agit (et ne se règle) que ventilateurs en Auto
#endif
    MI_PRINTFAN,
    MI_TEMPERATURE_AND_FANS,
#if HAS_CHAMBER_FILTRATION_API()
    MI_CHAMBER_FILTRATION,
#endif
#if HAS_LOADCELL()
    MI_LIVE_ADJUST_Z, // position with loadcell
#endif
    MI_FLOW_FACTOR,
#if EXTRUDERS > 1
    MI_FLOW_FACTORS,
#endif
#if HAS_FILAMENT_SENSORS_MENU()
    MI_FILAMENT_SENSORS,
#else
    MI_FILAMENT_SENSOR,
#endif
#if XL_ENCLOSURE_SUPPORT()
    MI_ENCLOSURE_ENABLE,
    MI_ENCLOSURE,
#endif
    MI_INPUT_SHAPER,
#if HAS_MMU2()
    MI_MMU_CUTTER,
    MI_MMU_INVOKE_MAINTENANCE,
#endif // HAS_MMU2()
    MI_USER_INTERFACE,
#if HAS_LIGHTS_MENU()
    MI_LIGHTS,
#endif
    MI_NETWORK,
    MI_PRINTER_FUNCTIONS,
#if DEVELOPMENT_ITEMS()
    MI_HARDWARE_TUNE,
#endif
    MI_LANG_AND_TIME,
    MI_INFO,
#if HAS_POWER_PANIC()
    MI_TRIGGER_POWER_PANIC,
#endif
    MI_MESSAGES>;

class ScreenMenuTune : public ScreenMenuTune__ {
public:
    constexpr static const char *label = N_("TUNE");
    ScreenMenuTune();

protected:
    virtual void windowEvent(window_t *sender, GUI_event_t event, void *param) override;
};
