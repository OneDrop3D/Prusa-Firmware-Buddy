// OneDrop3D : recopié tel quel dans la liste des #include de marlin_server.cpp, après filament_tracker.hpp, par son
// #include, à la même place (socle-5, T133 : déplacement pur, mêmes en-têtes dans le même ordre).
#if HAS_FILAMENT_TRACKER() && HAS_MMU2()
    #include <feature/od3d/spool_usage_od3d.hpp> // OneDrop3D (F13)
#endif
#if HAS_LOADCELL() && HAS_MMU2()
    #include <feature/od3d/pa_od3d.hpp> // OneDrop3D (F4)
    #include <feature/od3d/collision_od3d.hpp> // OneDrop3D (F38)
    #include <feature/od3d/measure_session_od3d.hpp> // OneDrop3D : séries de l'assistant de calibration
#endif
#include <option/has_input_shaper_calibration.h>
#include <option/has_manual_belt_tuning.h>
#if HAS_MANUAL_BELT_TUNING() && HAS_INPUT_SHAPER_CALIBRATION()
    #include <feature/od3d/calib_assistant_od3d.hpp> // OneDrop3D : assistant de calibration (INDX : série « Accéléromètre »)
#endif
#if HAS_CHAMBER_API()
    #include <feature/od3d/chamber_climate_od3d.hpp> // OneDrop3D (F29)
#endif
#if HAS_MMU2()
    #include <feature/od3d/ptfe_od3d.hpp> // OneDrop3D (F41)
    #include <feature/od3d/filament_memory_od3d.hpp> // OneDrop3D (F43)
    #include <feature/od3d/spool_remap_od3d.hpp> // OneDrop3D (17/12)
    #include <feature/od3d/hand_temps_od3d.hpp> // OneDrop3D (19/12)
    #include <feature/od3d/mmu_speed_od3d.hpp> // OneDrop3D (N4)
    #include <feature/od3d/mmu_rub_od3d.hpp> // OneDrop3D (T188)
    #include <feature/od3d/tip_od3d.hpp> // OneDrop3D (F10)
#endif
#if HAS_PAUSE()
    #include <feature/od3d/clean_resume_od3d.hpp> // OneDrop3D (F30)
#endif
#include <feature/od3d/accelerometer_od3d.hpp>
#include <feature/od3d/print_start_math_od3d.hpp>
#include <feature/od3d/preset_priority_od3d.hpp> // OneDrop3D (17/12) : préréglages prioritaires sur le fichier
#include <feature/od3d/pause_reason_od3d.hpp> // OneDrop3D (17/12) : raison d'une pause
#include <feature/od3d/stylo_od3d.hpp> // OneDrop3D : mode stylo (doc/od3d/STYLO.md)
#include <feature/od3d/plate_od3d.hpp> // OneDrop3D (08/12) : plateau posé
#include <feature/od3d/purge_bin_od3d.hpp> // OneDrop3D (27/12) : bac de purge
#include <option/has_nozzle_cleaner_lite.h>
#if HAS_NOZZLE_CLEANER_LITE()
    #include <feature/od3d/wiper_od3d.hpp> // OneDrop3D (T226) : essuyeur de buse
#endif
#include <feature/od3d/speed_map_od3d.hpp> // OneDrop3D (31/12) : vitesses que la paroi visible évite
