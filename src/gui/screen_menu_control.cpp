#include "screen_menu_control.hpp"
#include "img_resources.hpp"
#include <device/board.h>
#if XL_ENCLOSURE_SUPPORT()
    #include "xl_enclosure.hpp"
#endif

ScreenMenuControl::ScreenMenuControl()
    : ScreenMenuControlSpec(_(label)) {
    header.SetIcon(&img::calibrate_white_16x16);
#if HAS_OD3D_UI() // OneDrop3D : une icône par ligne
    Item<MI_AUTO_HOME>().SetIconId(&img::home_shape_16x16);
    Item<MI_DISABLE_MOTORS>().SetIconId(&img::power_16x16);
    #if HAS_COLDPULL()
    Item<MI_COLD_PULL>().SetIconId(&img::nozzle_16x16);
    #endif
    #if HAS_MMU2()
    Item<MI_MMU_LOAD_TEST_FILAMENT>().SetIconId(&img::load_16x16);
    #endif
#endif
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
