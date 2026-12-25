// OneDrop3D : recopié tel quel dans la liste des #include de gui.cpp, par son #include, à la même place (socle-5,
// T133 : déplacement pur, mêmes en-têtes dans le même ordre ; OD3D_SLEEP() reste défini pour la suite de gui.cpp).
#include <gui/od3d/perf_od3d.hpp> // OneDrop3D (lot UI-0) : latence entre l'entrée et la fin du dessin

#if HAS_OD3D_UI()
    #include <gui/od3d/accelerometer_guide_od3d.hpp> // OneDrop3D (audit du 22/12, n° 3)
    #include <gui/od3d/sleep_gui_od3d.hpp> // OneDrop3D (F39) : mode veille
    #include <gui/od3d/knob_marker_od3d.hpp> // OneDrop3D (19/12)
    #include <gui/od3d/motion_od3d.hpp> // OneDrop3D (25/12) : animations
    #include <gui/od3d/thumb_prep_od3d.hpp> // OneDrop3D (22/12) : images des fichiers préparées d'avance
    #include <gui/od3d/op_status_gui_od3d.hpp> // OneDrop3D (T113) : état des opérations sur le filament
    #include <feature/od3d/ui_sounds_od3d.hpp> // OneDrop3D (REGL-2) : tic au toucher
    #define OD3D_SLEEP() 1
#else
    #define OD3D_SLEEP() 0
#endif
#include <gui/od3d/screen_stylo_od3d.hpp> // OneDrop3D : mode stylo, écran du guide

