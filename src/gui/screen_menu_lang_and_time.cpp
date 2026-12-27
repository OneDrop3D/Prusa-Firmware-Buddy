/// @file
#include "screen_menu_lang_and_time.hpp"

#include <img_resources.hpp>
#include <option/has_od3d_ui.h>

ScreenMenuLangAndTime::ScreenMenuLangAndTime()
    : ScreenMenuLangAndTimeBase {
        _("LANGUAGE & TIME"),
        &img::settings_16x16,
    } {
    EnableLongHoldScreenAction();
#if HAS_OD3D_UI() // OneDrop3D : une icône par ligne
    Item<MI_LANGUAGE>().SetIconId(&img::language_16x16);
    Item<MI_TIMEZONE>().SetIconId(&img::clock_16x16);
    Item<MI_TIMEZONE_MIN>().SetIconId(&img::clock_16x16);
    Item<MI_TIMEZONE_SUMMER>().SetIconId(&img::sun_16x16);
    Item<MI_TIME_FORMAT>().SetIconId(&img::clock_16x16);
#endif
}

void ScreenMenuLangAndTime::windowEvent([[maybe_unused]] window_t *sender, GUI_event_t event, [[maybe_unused]] void *param) {
    // OneDrop3D (interface G) : nos menus ne capturent plus la molette (screen_menu.hpp), les entrées passent par
    // l'écran ; sans ce relais, molette, clic et retour ne faisaient plus rien (BUG-2, redémarrage forcé)
    if (event != GUI_event_t::LOOP) {
        ScreenMenuLangAndTimeBase::windowEvent(sender, event, param);
        return;
    }
    if (event == GUI_event_t::LOOP) {
#if PRINTER_IS_PRUSA_MINI()
        // Label MI_TIME_NOW doesn't have its own windowEvent, so update the time here.
        if (time_tools::update_time()) {
            Item<MI_TIME_NOW>().Invalidate();
        }
#endif /* PRINTER_IS_PRUSA_MINI() */
    }
}
