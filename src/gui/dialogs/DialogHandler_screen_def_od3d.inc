// OneDrop3D : recopié tel quel dans le corps de FSMScreenDef (DialogHandler.cpp) par son #include, à la même place
// (socle-5, T133 : déplacement pur, sans changement de code). Membre de la structure : il lit screen, open_base, change.

#if HAS_OD3D_UI()
    /// OneDrop3D : nos onglets (Screens::CloseAll) peuvent fermer l'écran de la machine à états depuis un écran ouvert
    /// au-dessus (« Changer les filaments » de l'association des outils, par exemple) alors qu'elle attend une réponse :
    /// plus rien ne l'affichait et l'imprimante restait bloquée. Il est rouvert, avec ses dernières données.
    static void reopen_if_lost(fsm::BaseData data) {
        if (gui_get_nesting() || Screens::Access()->IsScreenOnStack<Screen>()) {
            return;
        }
        if (open_base(screen, data)) {
            (void)change(data);
        }
    }
#endif
