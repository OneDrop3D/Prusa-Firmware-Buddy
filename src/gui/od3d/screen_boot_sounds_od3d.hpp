/// @file
/// OneDrop3D (demande du 08/12) : les éléments des sons de l'interface (ui_sounds_od3d.hpp) et de l'image de démarrage
/// (boot_image_od3d.hpp). Depuis le 08/12 au soir, les sons sont rangés dans Réglages › Son (une page d'un seul niveau)
/// et l'image dans Réglages › Écran (screen_settings_od3d.hpp).
#pragma once

#include "menu_items_od3d.hpp"
#include "menu_od3d.hpp"

#include <feature/od3d/ui_sounds_od3d.hpp>
#include <screen.hpp>
#include <WindowMenuItems.hpp>
#include <WindowMenuSwitch.hpp>

namespace od3d {

/// Coupés / Faible / Normal ; le choix se fait entendre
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

protected:
    void Loop() override; ///< REG-5 : grisé quand les sons de l'interface sont Coupés (aucun clic ne sortirait)
};

/// Sous le mode sonore de Prusa, ce qu'il fait (vérifié dans sound.cpp) ; l'écran Son est refait quand le mode change
class MI_NOTE_SOUND_MODE final : public MI_SECTION_BASE {
public:
    MI_NOTE_SOUND_MODE();
};

/// « Écouter les sons » : une ligne par son, qui le joue quand on la touche (ui_sounds::preview)
class MI_LISTEN_BASE : public IWindowMenuItem {
protected:
    explicit MI_LISTEN_BASE(ui_sounds::Cue cue);
    void click(IWindowMenu &) override;

private:
    ui_sounds::Cue cue;
};

template <ui_sounds::Cue cue_>
class MI_LISTEN final : public MI_LISTEN_BASE {
public:
    MI_LISTEN()
        : MI_LISTEN_BASE(cue_) {}
};

class MI_BOOT_IMAGE_IMPORT final : public MenuLink {
public:
    MI_BOOT_IMAGE_IMPORT();
    void click(IWindowMenu &) override;

protected:
    void Loop() override; ///< REGL-28 : grisé pendant une impression (l'écran se fige quelques secondes)
};

class MI_BOOT_IMAGE_PREVIEW final : public MenuLink {
public:
    MI_BOOT_IMAGE_PREVIEW();
    void click(IWindowMenu &) override;
};

class MI_BOOT_IMAGE_RESET final : public MenuLink {
public:
    MI_BOOT_IMAGE_RESET();
    void click(IWindowMenu &) override;

protected:
    void Loop() override; ///< REGL-28 : grisé pendant une impression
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
