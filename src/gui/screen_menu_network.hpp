/// @file
#pragma once

#include <gui/basic_screen_menu.hpp>
#include <gui/MItem_menus.hpp>
#include <gui/MItem_network.hpp>
#include <gui/MItem_tools.hpp> // OneDrop3D : MI_ALWAYS_HIDDEN
#include <option/buddy_enable_connect.h>
#include <option/has_esp.h>
#include <option/has_mmu2.h>
#include <option/has_nozzle_thermal_compensation.h>
#include <option/has_od3d_ui.h>
#include <printers.h>

using ScreenMenuNetworkBase = BasicScreenMenu<
#if HAS_ESP()
    MI_NET_INTERFACE_t,
#endif
    MI_NETWORK_STATUS,
#if HAS_ESP()
    MI_WIFI_SETTINGS,
#endif
    MI_ETH_SETTINGS,
#if BUDDY_ENABLE_CONNECT()
    MI_PRUSA_CONNECT,
#endif
#if !PRINTER_IS_PRUSA_iX()
    MI_PRUSALINK,
#endif
#if !(HAS_OD3D_UI()) // OneDrop3D : dans Système › Diagnostic
    MI_METRICS_SETTINGS,
#endif
    MI_ALWAYS_HIDDEN>;

class ScreenMenuNetwork final : public ScreenMenuNetworkBase {
public:
    ScreenMenuNetwork();
};
