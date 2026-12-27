// OneDrop3D : recopié tel quel dans _server_print_loop() (marlin_server.cpp), au départ d'une impression, après
// server.was_print_time_saved = false, par son #include, à la même place (socle-5, T133 : déplacement pur, sans changement de code). Il lit server.print_is_serial.
        od3d::planner_stats::on_print_start(); // OneDrop3D (08/12) : bilan de la file des mouvements
        od3d::quick_start::on_print_start(); // OneDrop3D (T213) : M2030 interrompu par une pause, oublié
#if HAS_SPOOL_JOIN() && HAS_MMU2()
        if (!server.print_is_serial) { // impression par l'USB : les outils employés ne sont pas connus
            od3d::apply_persistent_spool_joins(); // OneDrop3D (F3) : relais entre emplacements du MMU
        }
#endif
#if HAS_FILAMENT_TRACKER() && HAS_MMU2()
        od3d::spool_usage::on_print_start(); // OneDrop3D (F13)
#endif
#if HAS_MMU2()
        od3d::hand_temps::on_print_start(); // OneDrop3D (19/12) : températures choisies à la main oubliées
        // OneDrop3D (F43) : le T du G-code de départ reprend le filament gardé ; pas à la reprise d'une position (U-07)
        od3d::filament_memory::on_print_start(server.print_is_serial || media_position() == 0);
    #if HAS_SPOOL_JOIN()
        od3d::spool_remap::on_print_start(!server.print_is_serial && media_position() == 0); // OneDrop3D (17/12)
    #endif
#endif
#if HAS_MANUAL_BELT_TUNING() && HAS_INPUT_SHAPER_CALIBRATION()
        od3d::calib_assistant::on_print_start(); // OneDrop3D : une série de l'assistant en pause finit (CAL-2)
#endif
#if HAS_LOADCELL() && HAS_MMU2()
        od3d::pa::on_print_start(!server.print_is_serial); // OneDrop3D (F4) : et mesure automatique du PA (M1994 A)
        od3d::collision::on_print_start(); // OneDrop3D (F38) : chocs oubliés, accéléromètre vérifié (tête à l'arrêt)
#endif
#if HAS_CHAMBER_API()
        od3d::chamber_climate::on_print_start(); // OneDrop3D (F29) : une descente douce en cours s'arrête
#endif
#if HAS_PAUSE()
        od3d::clean_resume::on_print_start(); // OneDrop3D (F30) : remplissage oublié, types de tracé selon le réglage
#endif
        od3d::preset_priority::on_print_start(!server.print_is_serial); // OneDrop3D (17/12) : préréglages prioritaires
        od3d::stylo::on_print_start(!server.print_is_serial && GCodeInfo::getInstance().is_od3d_stylo()); // OneDrop3D
#if HAS_NOZZLE_CLEANER_LITE()
        od3d::wiper::on_print_start(server.print_is_serial || media_position() == 0); // OneDrop3D (T226) ; après stylo
#endif
#if OD3D_PURGE_BIN()
        od3d::purge_bin::on_print_start(!server.print_is_serial && media_position() == 0); // OneDrop3D (27/12) ; après stylo
#endif
