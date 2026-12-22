// OneDrop3D : recopié tel quel dans la liste des #include de DialogHandler.cpp, à la même place (socle-5, T133 :
// déplacement pur, mêmes en-têtes dans le même ordre).
#include <option/has_mmu2.h>
#include <option/has_nozzle_thermal_compensation.h>
#include <option/has_od3d_ui.h>
#if HAS_OD3D_UI()
    #include <gui/od3d/screen_printing_od3d.hpp> // OneDrop3D : interface G
    #include <gui_media_events.hpp>
    #include <marlin_client.hpp>
    #include <gui/od3d/screen_progress_od3d.hpp>
    #include <gui/od3d/island_od3d.hpp>
    #include <gui/od3d/atelier_od3d.hpp>
    #include <gui/od3d/op_status_gui_od3d.hpp>
    #include <gui/od3d/status_sheet_od3d.hpp>
    #include <gui/od3d/dialog_wait_od3d.hpp>
    #include <gui/od3d/screen_calib_assistant_od3d.hpp>
    #include <gui/od3d/widgets_od3d.hpp>
    #include <i18n.h>
#else
    #include <gui/screen/screen_filament_change.hpp>
#endif
