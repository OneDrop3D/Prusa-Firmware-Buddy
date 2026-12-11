// OneDrop3D : recopié tel quel au début de FSMPrintDef::close() (DialogHandler.cpp) par son #include, à la même place
// (socle-5, T133 : déplacement pur, sans changement de code). Corps de fonction : ses return sortent de close().
#if HAS_OD3D_UI()
        if constexpr (fsm == ClientFSM::Printing) {
            // OneDrop3D : seulement recouverte par une autre machine (changement d'outil du MMU, alerte...) : Prusa
            // fermait tous les écrans à chaque fois, l'utilisateur perdait sa place pendant toute l'impression
            if (marlin_vars().peek_fsm_states([](const auto &states) { return states.is_active(ClientFSM::Printing); })) {
                return;
            }
            shown = false;
            // Écran Impression déjà quitté (fin laissée par un onglet, voir update_screen) : on reste où on est
            if (!Screens::Access()->IsScreenOnStack<od3d::ScreenPrinting>()) {
                return;
            }
        }
#endif
