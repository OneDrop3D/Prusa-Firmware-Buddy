// OneDrop3D (T135) : inclus dans le corps de ScreenFSM (screen_fsm.hpp), section protected:. Les écrans des machines à
// états de Prusa (autotests, calibrations, préchauffage, réseau…) : l'en-tête puis le contenu, de haut en bas, le fond
// entre eux seulement (od3d::draw_whole). window_frame_t::draw effaçait d'abord tout l'écran d'un aplat, en-tête compris.
    void draw() override {
        if (!od3d::draw_whole(*this, getFirstNormal(), getLastNormal())) {
            screen_t::draw();
        }
    }
