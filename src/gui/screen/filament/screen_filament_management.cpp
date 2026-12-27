#include "screen_filament_management.hpp"

#include <img_resources.hpp>
#include <option/has_od3d_ui.h>

ScreenFilamentManagement::ScreenFilamentManagement()
    : ScreenMenu(_("FILAMENT MANAGEMENT")) {
#if HAS_OD3D_UI()
    Item<MI_EDIT_FILAMENTS>().SetIconId(&img::user_filament_16x16);
    Item<MI_REORDER_FILAMENTS>().SetIconId(&img::transfer_icon_16x16);
    Item<MI_FILAMENTS_VISIBILITY>().SetIconId(&img::eye_16x16);
#endif
}
