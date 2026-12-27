/// @file
#pragma once

#include <basic_screen_menu.hpp>
#include "MItem_menus.hpp"
#include <screen_menu_statistics.hpp>
#include <option/has_od3d_ui.h>
#if HAS_OD3D_UI()
    #include <gui/od3d/menu_items_od3d.hpp>
#endif

using ScreenMenuInfo__ = BasicScreenMenu<
#if HAS_OD3D_UI()
    od3d::MI_UPDATE, // OneDrop3D (27/12) : la version et sa mise à jour ; à la place du tutoriel de Prusa, en bas
#endif
    MI_STATISTICS,
    MI_NETWORK_STATUS,
    MI_SENSOR_INFO,
#if HAS_OD3D_UI()
    MI_VERSION_INFO
#else
    MI_VERSION_INFO,
    MI_HELP_FW_UPDATE
#endif
    >;

class ScreenMenuInfo final : public ScreenMenuInfo__ {
public:
    ScreenMenuInfo();
};
