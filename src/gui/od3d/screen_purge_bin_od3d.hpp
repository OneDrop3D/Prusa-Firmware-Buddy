/// @file
/// OneDrop3D (27/12) : Réglages › Matériel › « Bac de purge » (feature/od3d/purge_bin_od3d.hpp) : posé ou non, où la buse verse,
/// recul du filament pendant la brosse. Menu de Prusa dessiné en style G (menu_od3d).
#pragma once

#include "menu_items_od3d.hpp"
#include "menu_od3d.hpp"

#include <basic_screen_menu.hpp>
#include <WindowMenuItems.hpp>
#include <WindowMenuSpin.hpp>

namespace od3d {

class MI_PURGE_BIN final : public MenuLink {
public:
    MI_PURGE_BIN();
    void click(IWindowMenu &) override;
};

class MI_PURGE_BIN_ON final : public WI_ICON_SWITCH_OFF_ON_t {
public:
    MI_PURGE_BIN_ON();

protected:
    void OnChange(size_t) override;
};

class MI_PURGE_BIN_X final : public WiSpin {
public:
    MI_PURGE_BIN_X();
    void OnClick() override;
};

class MI_PURGE_BIN_RETRACT final : public WiSpin {
public:
    MI_PURGE_BIN_RETRACT();
    void OnClick() override;
};

/// La tête va au-dessus du bac : ce qui en sort tombera là
class MI_PURGE_BIN_SHOW final : public MenuLink {
public:
    MI_PURGE_BIN_SHOW();
    void click(IWindowMenu &) override;
};

class ScreenPurgeBin final : public BasicScreenMenu<MI_PURGE_BIN_ON, MI_PURGE_BIN_X, MI_PURGE_BIN_SHOW, MI_PURGE_BIN_RETRACT,
                                 MI_NOTE<N_("At the start, the purge falls into the bin,\nnot on the sheet. At the end too.")>> {
public:
    ScreenPurgeBin();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void enable_lines();
};

} // namespace od3d
