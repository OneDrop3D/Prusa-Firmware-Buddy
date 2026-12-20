#include "screen_menu_control.hpp"
#include "img_resources.hpp"
#include <device/board.h>
#if XL_ENCLOSURE_SUPPORT()
    #include "xl_enclosure.hpp"
#endif

ScreenMenuControl::ScreenMenuControl()
    : ScreenMenuControlSpec(_(label)) {
    header.SetIcon(&img::calibrate_white_16x16);
}

void ScreenMenuControl::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    // OneDrop3D (NAV-9) : l'appui long revient, comme partout (STYLE.md § 7) ; « Déplacer Z » de Prusa reste dans la liste
#if XL_ENCLOSURE_SUPPORT()
    if (event == GUI_event_t::LOOP) {
        if (xl_enclosure.is_active() && Item<MI_ENCLOSURE>().IsHidden()) {
            SwapVisibility<MI_ENCLOSURE, MI_ENCLOSURE_ENABLE>();
        } else if (!xl_enclosure.is_active() && Item<MI_ENCLOSURE_ENABLE>().IsHidden()) {
            SwapVisibility<MI_ENCLOSURE_ENABLE, MI_ENCLOSURE>();
        }
    }
#endif

    ScreenMenu::windowEvent(sender, event, param);
}
