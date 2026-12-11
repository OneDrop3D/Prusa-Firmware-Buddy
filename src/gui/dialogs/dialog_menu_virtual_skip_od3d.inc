// OneDrop3D : recopié tel quel dans le corps de la classe Menu (dialog_menu_virtual.cpp), section protected:, par son
// #include, à la même place (socle-5, T133 : déplacement pur, sans changement de code).
    /// OneDrop3D (T102) : la ligne « Retour » que l'appelant met en tête est cachée (la flèche de l'en-tête, le balayage
    /// et l'appui long ferment le dialogue) ; les numéros rendus restent ceux de l'appelant
    static uint8_t starts_with_return(const Config &config) {
        if (config.item_count <= 0) {
            return 0;
        }
        ItemVariant probe;
        config.setup_f(0, probe);
        return probe.holds_alternative<MI_RETURN>() ? 1 : 0;
    }

