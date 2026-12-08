/// @file
/// OneDrop3D (demande du 08/12) : « Démarrage et sons » : sons de l'interface (ui_sounds_od3d.hpp) et image de
/// démarrage (boot_image_od3d.hpp). Menu de Prusa dessiné en style G (menu_od3d) ; le rangement dans les Réglages est
/// fait ailleurs (MI_BOOT_SOUNDS).
#pragma once

#include <basic_screen_menu.hpp>
#include <screen.hpp>
#include <WindowMenuItems.hpp>
#include <WindowMenuSwitch.hpp>

namespace od3d {

/// Ouvre « Démarrage et sons »
class MI_BOOT_SOUNDS final : public IWindowMenuItem {
public:
    MI_BOOT_SOUNDS();
    void click(IWindowMenu &) override;
};

/// Coupés / Doux / Normal ; le choix se fait entendre
class MI_UI_SOUNDS final : public MenuItemSwitch {
public:
    MI_UI_SOUNDS();

protected:
    bool on_item_selected(const OnItemSelectedArgs &args) override;
};

class MI_TOUCH_CLICK final : public WI_ICON_SWITCH_OFF_ON_t {
public:
    MI_TOUCH_CLICK();
    void OnChange(size_t) override;
};

class MI_BOOT_IMAGE_IMPORT final : public IWindowMenuItem {
public:
    MI_BOOT_IMAGE_IMPORT();
    void click(IWindowMenu &) override;
};

class MI_BOOT_IMAGE_PREVIEW final : public IWindowMenuItem {
public:
    MI_BOOT_IMAGE_PREVIEW();
    void click(IWindowMenu &) override;
};

class MI_BOOT_IMAGE_RESET final : public IWindowMenuItem {
public:
    MI_BOOT_IMAGE_RESET();
    void click(IWindowMenu &) override;
};

class ScreenBootSounds final : public BasicScreenMenu<MI_UI_SOUNDS, MI_TOUCH_CLICK, MI_BOOT_IMAGE_IMPORT, MI_BOOT_IMAGE_PREVIEW, MI_BOOT_IMAGE_RESET> {
public:
    ScreenBootSounds();
};

/// L'image de démarrage en plein écran ; un clic ou un toucher ramène au menu
class ScreenBootImagePreview final : public screen_t {
public:
    ScreenBootImagePreview();

protected:
    void unconditionalDraw() override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    bool closing = false;
};

} // namespace od3d
