// OneDrop3D : recopié tel quel dans cycle() (marlin_server.cpp), entre filament_usage_tracker().step() et
// safety_timer().step(), par son #include, à la même place (socle-5, T133 : déplacement pur, sans changement de code).
#if HAS_FILAMENT_TRACKER() && HAS_MMU2()
    od3d::spool_usage::step(); // OneDrop3D (F13) : poids des bobines
#endif
#if HAS_CHAMBER_API()
    od3d::chamber_climate::step(); // OneDrop3D (F29) : plafond de la chambre, descente douce du plateau
#endif
#if HAS_LOADCELL() && HAS_MMU2()
    od3d::collision::step(); // OneDrop3D (F38) : sécurité collision pendant l'impression
    od3d::session::step(); // OneDrop3D : depuis quand le plateau tient sa consigne pendant une série de l'assistant
#endif
    od3d::pause_reason::step(server.print_state); // OneDrop3D (17/12) : raison de la pause ; après collision::step, qui peut la demander
#if HAS_MMU2()
    od3d::ptfe::step(); // OneDrop3D (F41) : position de la poulie quand le capteur de l'extrudeur voit le filament
    od3d::filament_memory::step(); // OneDrop3D (F43) : filament chargé retenu après un redémarrage
    #if HAS_SPOOL_JOIN()
    od3d::spool_remap::step(); // OneDrop3D (17/12) : bobine d'un outil changée avant le premier T
    #endif
    od3d::hand_temps::step(); // OneDrop3D (19/12) : température d'impression choisie à la main, posée tout de suite
    od3d::mmu_speed::step(); // OneDrop3D (N4) : avance lente pendant les cycles de M2002
    od3d::mmu_rub::step(); // OneDrop3D (T188) : phases du MMU et « J'entends frotter » pendant M2007
    od3d::tip::step(); // OneDrop3D (F10) : pointe du filament à chaque changement d'outil
#endif

    if (const auto speed = od3d::speed_mode::step_waiting(feedrate_percentage, planner.max_printed_z)) {
        feedrate_percentage = int16_t(*speed); // OneDrop3D (IMP-202) : le mode rapide choisi, après la première couche
    }
    od3d::planner_stats::step(); // OneDrop3D (M1) : temps des étapes du départ, pour /usb/OD3D_PLAN.CSV
    od3d::sleep::step(); // OneDrop3D (F39) : coupures du mode veille ; il remplace la coupure des moteurs de Prusa
    od3d::stylo::step(); // OneDrop3D : mode stylo, aucune chauffe, stylo peut-être monté (E12)
