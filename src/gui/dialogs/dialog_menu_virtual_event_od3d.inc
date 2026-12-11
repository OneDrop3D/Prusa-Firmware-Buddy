// OneDrop3D : recopié tel quel dans le corps de la classe Dialog (dialog_menu_virtual.cpp), avant private:, par son
// #include, à la même place (socle-5, T133 : déplacement pur, sans changement de code). Il ouvre une section protected: comme avant.
// T135 : draw() en plus, de haut en bas sans aplat.
protected:
    /// OneDrop3D (T102) : l'appui long ferme le dialogue, comme la flèche et le balayage
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override {
        if (event == GUI_event_t::HELD_RELEASED) {
            Screens::Access()->close_dialog();
            return;
        }
        IDialog::windowEvent(sender, event, param);
    }

    /// OneDrop3D (T135) : l'en-tête puis la liste, de haut en bas, le fond entre eux seulement ; window_frame_t::draw
    /// effaçait d'abord tout l'écran d'un aplat
    void draw() override {
        if (!od3d::draw_whole(*this, getFirstNormal(), getLastNormal())) {
            IDialog::draw();
        }
    }

