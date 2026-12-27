/// @file
/// OneDrop3D (08/12) : Réglages › Plateau (plate_od3d.hpp) : plateau posé, températures du lit des plateaux froids.
#pragma once

#include "menu_items_od3d.hpp"
#include "menu_od3d.hpp" // MI_NOTE

#include <basic_screen_menu.hpp>
#include <feature/od3d/plate_od3d.hpp>
#include <gui/menu_item/menu_item_select_menu.hpp>
#include <WindowMenuItems.hpp>
#include <WindowMenuSpin.hpp>

namespace od3d {

/// Nom du plateau tel qu'affiché (aperçu avant l'impression)
string_view_utf8 plate_name(plate::Id id);

/// Entrée « Plateau » des Réglages : ouvre ScreenPlate
class MI_PLATE_SETTINGS final : public MenuLink {
public:
    MI_PLATE_SETTINGS();
    void click(IWindowMenu &) override;
};

class MI_PLATE final : public MenuItemSelectMenu {
public:
    MI_PLATE();
    int item_count() const override;
    string_view_utf8 build_item_text(int index, StringViewUtf8ParamBase &params) const override;

protected:
    bool on_item_selected(const OnItemSelectedArgs &args) override;
};

/// Lit du PLA (pla) ou du PETG sur le plateau froid posé ; caché pour les autres plateaux (ScreenPlate)
class MI_PLATE_TEMP : public WiSpin {
public:
    MI_PLATE_TEMP(plate::Material m, const string_view_utf8 &label);
    void OnClick() override;
    void sync(plate::Id id); ///< valeur du plateau id, caché s'il n'est pas froid

private:
    plate::Material material;
};

class MI_PLATE_PLA final : public MI_PLATE_TEMP {
public:
    MI_PLATE_PLA();
};

class MI_PLATE_PETG final : public MI_PLATE_TEMP {
public:
    MI_PLATE_PETG();
};

/// Hauteur de la première couche sur le plateau posé
class MI_PLATE_Z final : public WiSpin {
public:
    MI_PLATE_Z();
    void OnClick() override;
};

class ScreenPlate final : public BasicScreenMenu<MI_PLATE, MI_PLATE_Z, MI_PLATE_PLA, MI_PLATE_PETG,
                              MI_NOTE<N_("Smooth, satin or textured: same temperatures.\nOnly the 1st layer height follows the grain.")>> {
public:
    ScreenPlate();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void sync();
    plate::Id shown;
};

} // namespace od3d
