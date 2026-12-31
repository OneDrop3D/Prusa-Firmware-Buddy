// OneDrop3D : recopié tel quel au début de finalize_print() (marlin_server.cpp) par son #include, à la même place
// (socle-5, T133 : déplacement pur, sans changement de code). Il lit le paramètre finished.
#if OD3D_PURGE_BIN()
    od3d::purge_bin::on_print_end(); // OneDrop3D (27/12)
#endif
    od3d::stylo::on_print_end(); // OneDrop3D : mode stylo, tout est remis comme avant
    Motion_Parameters::reset(); // OneDrop3D (T227) : M201, M203, M204 et M205 du fichier ne restent pas après lui (fin ou annulation)
    od3d::speed_mode::quiet = false; // OneDrop3D (retour du 26/11) : le mode Silencieux ne vaut que pour cette impression
    od3d::feature_marks::set_careful(false); // OneDrop3D (T234) : le mode Soigné non plus
    od3d::feature_marks::current = od3d::feature_marks::other;
    od3d::speed_mode::waiting = -1; // OneDrop3D (IMP-202) : un mode rapide en attente aussi
    feedrate_percentage = 100; // OneDrop3D (MOUV-3) : la vitesse du mode non plus (déplacements à la main, impression par l'USB)
    od3d::planner_stats::on_print_end(finished); // OneDrop3D (08/12) : ligne de /usb/OD3D_PLAN.CSV
#if HAS_FILAMENT_TRACKER() && HAS_MMU2()
    od3d::spool_usage::on_print_end(); // OneDrop3D (F13) : poids des bobines et dernière impression
#endif
