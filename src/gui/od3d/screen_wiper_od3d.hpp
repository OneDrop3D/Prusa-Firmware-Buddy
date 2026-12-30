/// @file
/// OneDrop3D (T226) : Réglages › Impression › « Essuyeur de buse » (feature/od3d/wiper_od3d.hpp). Sorte (chacune a ses
/// gestes de départ), nettoyage toutes les N couches, place relevée pas à pas par son assistant. Menu de Prusa dessiné en style G
/// (menu_od3d).
#pragma once

#include <basic_screen_menu.hpp>
#include <gui/menu_item/menu_item_select_menu.hpp>
#include <i_window_menu_item.hpp>
#include <WindowItemFormatableLabel.hpp>
#include <WindowMenuSpin.hpp>

#include "menu_items_od3d.hpp"

namespace od3d {

class MI_WIPER final : public MenuLink {
public:
    MI_WIPER();
    void click(IWindowMenu &) override;
};

class MI_WIPER_KIND final : public MenuItemSelectMenu {
public:
    MI_WIPER_KIND();
    int item_count() const override;
    string_view_utf8 build_item_text(int index, StringViewUtf8ParamBase &params) const override;

protected:
    bool on_item_selected(const OnItemSelectedArgs &args) override;
};

/// Essuyeurs moins connus, à la place donnée par leur auteur (feature/od3d/wiper_presets_od3d.hpp)
class MI_WIPER_MORE final : public MenuItemSelectMenu {
public:
    MI_WIPER_MORE();
    int item_count() const override;
    string_view_utf8 build_item_text(int index, StringViewUtf8ParamBase &params) const override;

protected:
    bool on_item_selected(const OnItemSelectedArgs &args) override;
};

/// Couches entre deux nettoyages, 0 : jamais pendant l'impression
class MI_WIPER_EVERY final : public WiSpin {
public:
    MI_WIPER_EVERY();
    void OnClick() override;
};

class MI_WIPER_MOUNT final : public MenuItemSelectMenu {
public:
    MI_WIPER_MOUNT();
    int item_count() const override;
    string_view_utf8 build_item_text(int index, StringViewUtf8ParamBase &params) const override;

protected:
    bool on_item_selected(const OnItemSelectedArgs &args) override;
};

class MI_WIPER_MOVE final : public MenuLink {
public:
    MI_WIPER_MOVE();
    void click(IWindowMenu &) override;
};

/// La place de l'essuyeur, pas à pas (screen_wiper_guide_od3d.hpp)
class MI_WIPER_GUIDE final : public MenuLink {
public:
    MI_WIPER_GUIDE();
    void click(IWindowMenu &) override;
};

/// Une ligne dont la valeur suit les réglages (0 : rangées ; 1 : dernier résultat)
class MI_WIPER_VALUE : public WI_LAMBDA_LABEL_t {
public:
    explicit MI_WIPER_VALUE(uint8_t which);
    void click(IWindowMenu &) override;

protected:
    void Loop() override;

private:
    uint8_t which;
    uint8_t revision;
};

template <uint8_t which_>
class MI_WIPER_VALUE_N final : public MI_WIPER_VALUE {
public:
    MI_WIPER_VALUE_N()
        : MI_WIPER_VALUE(which_) {}
};

class MI_WIPER_ROWS_CLEAR final : public MenuLink {
public:
    MI_WIPER_ROWS_CLEAR();
    void click(IWindowMenu &) override;
};

class MI_WIPER_DEPTH final : public WiSpin {
public:
    MI_WIPER_DEPTH();
    void OnClick() override;
};

class MI_WIPER_PASSES final : public WiSpin {
public:
    MI_WIPER_PASSES();
    void OnClick() override;
};

class MI_WIPER_TEST final : public MenuLink {
public:
    MI_WIPER_TEST();
    void click(IWindowMenu &) override;
};

class ScreenWiper final : public BasicScreenMenu<MI_WIPER_KIND, MI_WIPER_MORE, MI_WIPER_EVERY, MI_WIPER_TEST, MI_WIPER_VALUE_N<1>,
                              MI_SECTION<N_("Wiper position")>, MI_WIPER_MOUNT, MI_WIPER_GUIDE,
                              MI_SECTION<N_("Wiping")>, MI_WIPER_DEPTH, MI_WIPER_PASSES, MI_WIPER_MOVE, MI_WIPER_VALUE_N<0>, MI_WIPER_ROWS_CLEAR> {
public:
    ScreenWiper();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override; ///< le résultat de l'action demandée arrive

private:
    void enable_lines();
};

} // namespace od3d
