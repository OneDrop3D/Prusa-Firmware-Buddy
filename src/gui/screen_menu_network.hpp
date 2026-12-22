/// @file
#pragma once

#include <array>

#include <gui/basic_screen_menu.hpp>
#include <gui/MItem_menus.hpp>
#include <gui/MItem_network.hpp>
#include <gui/MItem_tools.hpp> // OneDrop3D : MI_ALWAYS_HIDDEN
#include <option/buddy_enable_connect.h>
#include <option/has_esp.h>
#include <option/has_mmu2.h>
#include <option/has_nozzle_thermal_compensation.h>
#include <option/has_od3d_ui.h>
#if HAS_OD3D_UI()
    #include <gui/od3d/menu_items_od3d.hpp>
    #include <gui/od3d/menu_od3d.hpp> // MI_SECTION
#endif
#include <printers.h>

using ScreenMenuNetworkBase = BasicScreenMenu<
#if HAS_OD3D_UI()
    od3d::MI_SECTION<N_("Connection")>, // OneDrop3D : REG-6, plus de 6 lignes
#endif
#if HAS_ESP()
    MI_NET_INTERFACE_t,
#endif
    MI_NETWORK_STATUS,
#if HAS_ESP()
    MI_WIFI_SETTINGS,
#endif
    MI_ETH_SETTINGS,
#if HAS_OD3D_UI()
    od3d::MI_SECTION<N_("Services")>,
#endif
#if BUDDY_ENABLE_CONNECT()
    MI_PRUSA_CONNECT,
#endif
#if !PRINTER_IS_PRUSA_iX()
    MI_PRUSALINK,
#endif
#if HAS_OD3D_UI()
    od3d::MI_PAIR_PRINTFORGE, // OneDrop3D : association de PrintForge ; les métriques sont dans Système › Diagnostic
#else
    MI_METRICS_SETTINGS,
#endif
    MI_ALWAYS_HIDDEN>;

class ScreenMenuNetwork final : public ScreenMenuNetworkBase {
public:
    ScreenMenuNetwork();

#if HAS_OD3D_UI()
protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void show_state(); ///< OneDrop3D : l'adresse, PrusaLink et Connect activés ou non, sans ouvrir

    std::array<char, 64> address {};
#endif
};
