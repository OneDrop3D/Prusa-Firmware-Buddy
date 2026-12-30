/// @file
/// OneDrop3D (30/12) : Réglages › Matériel › « Aérations du haut » : coupées, automatiques ou à la main (réglage de Prusa), et la
/// place du levier quand ce n'est pas celui de Prusa (feature/od3d/vents_od3d.hpp).
#pragma once

#include "menu_items_od3d.hpp"
#include "menu_od3d.hpp"

#include <basic_screen_menu.hpp>
#include <MItem_hardware.hpp>
#include <option/has_indx.h>
#include <WindowMenuItems.hpp>
#include <WindowMenuSpin.hpp>

namespace od3d {

class MI_VENTS final : public MenuLink {
public:
    MI_VENTS();
    void click(IWindowMenu &) override;
};

/// La tête pousse le levier : 0 ouvrir, 1 fermer
class MI_VENT_TEST : public MenuLink {
public:
    explicit MI_VENT_TEST(bool close);
    void click(IWindowMenu &) override;

private:
    bool close;
};
template <bool close_>
class MI_VENT_TEST_N final : public MI_VENT_TEST {
public:
    MI_VENT_TEST_N()
        : MI_VENT_TEST(close_) {}
};

#if !HAS_INDX()
class MI_VENT_CUSTOM final : public WI_ICON_SWITCH_OFF_ON_t {
public:
    MI_VENT_CUSTOM();

protected:
    void OnChange(size_t) override;
};

/// 0 : ligne du levier (Y) ; 1, 2 : ouvrir, de et jusqu'à ; 3, 4 : fermer, de et jusqu'à
class MI_VENT_PLACE : public WiSpin {
public:
    explicit MI_VENT_PLACE(uint8_t which);
    void OnClick() override;

private:
    uint8_t which;
};
template <uint8_t which_>
class MI_VENT_PLACE_N final : public MI_VENT_PLACE {
public:
    MI_VENT_PLACE_N()
        : MI_VENT_PLACE(which_) {}
};
#endif

class ScreenVents final : public BasicScreenMenu<MI_SWITCH_VENT_MECHANISM, MI_NOTE<N_("Auto: the head pushes the lever.\nNo lever, or an MMU on top: Off.")>, MI_VENT_TEST_N<false>, MI_VENT_TEST_N<true>
#if !HAS_INDX()
                              ,
                              MI_SECTION<N_("Where is the lever")>, MI_VENT_CUSTOM, MI_VENT_PLACE_N<0>, MI_VENT_PLACE_N<1>, MI_VENT_PLACE_N<2>, MI_VENT_PLACE_N<3>, MI_VENT_PLACE_N<4>
#endif
                              > {
public:
    ScreenVents();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void enable_lines();
};

} // namespace od3d
