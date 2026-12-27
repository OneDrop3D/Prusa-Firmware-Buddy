/// @file
#include "screen_menu_user_interface.hpp"

#include <img_resources.hpp>

ScreenMenuUserInterface::ScreenMenuUserInterface()
    : ScreenMenuUserInterface__ {
        _("USER INTERFACE"),
        &img::settings_16x16,
    } {
    EnableLongHoldScreenAction();
#if HAS_OD3D_UI()
    // OneDrop3D : une icône par ligne, celle des mêmes réglages chez nous
    Item<MI_FOOTER_SETTINGS>().SetIconId(&img::display_16x16);
    Item<MI_SOUND_MODE>().SetIconId(&img::speaker_16x16);
    Item<MI_SORT_FILES>().SetIconId(&img::folder_full_16x16);
    Item<MI_PRINT_PROGRESS_TIME>().SetIconId(&img::clock_16x16);
    Item<MI_TIMEOUT>().SetIconId(&img::clock_16x16);
    Item<MI_FILAMENT_CHANGE_PREHEAT_ALL>().SetIconId(&img::temperature_16x16);
    #if HAS_TOOL_MAPPING()
    Item<MI_TOOL_MAPPING_PRESET>().SetIconId(&img::spool_16x16);
    #endif
    Item<MI_ASK_COLOR_ON_LOAD>().SetIconId(&img::user_filament_16x16);
    #if HAS_ILI9488_DISPLAY()
    Item<MI_DISPLAY_BAUDRATE>().SetIconId(&img::speed_16x16);
    #endif
    #if HAS_TOUCH()
    Item<MI_ENABLE_TOUCH>().SetIconId(&img::touch_16x16);
    Item<TOUCH_SIG_WORKAROUND>().SetIconId(&img::touch_16x16);
    #endif
#endif
}
