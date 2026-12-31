// OneDrop3D : recopié tel quel à la fin de settings_load() (marlin_server.cpp) par son #include, à la même place
// (socle-5, T133 : déplacement pur, sans changement de code).

#if ENABLED(OD3D_SKEW_CORRECTION_XY)
    od3d::skew::load(); // OneDrop3D (F15) : équerrage XY enregistré
#endif
#if ENABLED(OD3D_MPCTEMP)
    od3d::mpc::load(); // OneDrop3D (F7, F8) : régulation PID / MPC, modèle MPC, température selon le débit
#endif
#if ENABLED(OD3D_FAN_LEAD)
    od3d::lookahead::load(); // OneDrop3D (F26) : avance du ventilateur pièce
#endif
#if HAS_LOADCELL() && HAS_MMU2()
    od3d::collision::load(); // OneDrop3D (F38) : sécurité collision
#endif
#if HAS_PAUSE()
    od3d::clean_resume::load(); // OneDrop3D (F30) : types de tracé à la lecture du fichier, selon le réglage
#endif
    od3d::speed_map::load_wall_speeds(); // OneDrop3D (31/12) : vitesses que la paroi visible évite
