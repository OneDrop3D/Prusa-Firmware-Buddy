// OneDrop3D : recopié dans la liste des #include de pause.cpp, juste après le #if HAS_MMU2() de Prusa, par son
// #include (socle-5, T133 : déplacement pur, mêmes en-têtes dans le même ordre et sous les mêmes conditions ; les
// trois premiers étaient dans le #if HAS_MMU2() de Prusa, ils sont ici dans le même #if).
#if HAS_MMU2()
    #include <feature/od3d/filament_memory_od3d.hpp> // OneDrop3D (F43)
    #include <feature/od3d/load_cancel_od3d.hpp> // OneDrop3D (T95)
    #include <feature/od3d/filament_memory_math_od3d.hpp>
    #include <feature/od3d/spool_usage_od3d.hpp> // OneDrop3D (F13)
#endif
#include <feature/od3d/purge_bin_od3d.hpp> // OneDrop3D (27/12) : bac de purge
#include <feature/od3d/speed_mode_od3d.hpp> // OneDrop3D (audit du 22/12, n° 14)
#include <option/has_loadcell.h>
#if HAS_LOADCELL() && HAS_MMU2()
    #include <feature/od3d/measure_session_od3d.hpp> // OneDrop3D : série de l'assistant de calibration
    #include <feature/od3d/pa_od3d.hpp> // OneDrop3D : mesure automatique du PA au départ d'une impression
#endif
