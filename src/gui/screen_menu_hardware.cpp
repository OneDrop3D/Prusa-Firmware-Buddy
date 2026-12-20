/// @file
#include "screen_menu_hardware.hpp"

#include "ScreenHandler.hpp"
#include <img_resources.hpp>
#include <lang/i18n.h>

ScreenMenuHardware::ScreenMenuHardware()
    : ScreenMenuHardwareBase {
        _("HARDWARE"),
        &img::settings_16x16,
    } {}

void ScreenMenuHardware::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    // OneDrop3D (NAV-9) : l'appui long revient, comme partout (STYLE.md § 7) ; les réglages expérimentaux s'ouvrent par
    // l'appui long de l'onglet Réglages
    ScreenMenu::windowEvent(sender, event, param);
}
