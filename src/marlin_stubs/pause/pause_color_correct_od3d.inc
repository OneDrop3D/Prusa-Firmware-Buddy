// OneDrop3D : recopié tel quel au début de Pause::color_correct_ask_process() (pause.cpp) par son #include, à la même
// place (socle-5, T133 : déplacement pur, sans changement de code). Corps de fonction : son return sort de la fonction.
#if HAS_LOADCELL() && HAS_MMU2()
    // OneDrop3D : pendant une série de l'assistant de calibration, pas de « Couleur correcte ? » (retour du 23/11 : une
    // série sans intervention) ; la purge du test sur le plateau suit le chargement. De même pour la mesure automatique du PA
    // au départ d'une impression (M-01 ; retour du 25/11 : « pour que tout puisse être automatique »)
    if (od3d::session::in_series() || od3d::pa::auto_active()) {
        set(LoadState::load_finalize);
        return;
    }
#endif
