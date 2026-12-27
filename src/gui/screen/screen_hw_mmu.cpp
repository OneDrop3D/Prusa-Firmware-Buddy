#include "screen_hw_mmu.hpp"

#include <i18n.h>
#include <img_resources.hpp>
#include <option/has_od3d_ui.h>

ScreenMenuHwMmu::ScreenMenuHwMmu()
    : ScreenMenu(_("MMU tube")) {
#if HAS_OD3D_UI()
    Item<MI_MMU_FRONT_PTFE_LENGTH>().SetIconId(&img::width_16x16);
#endif
}
