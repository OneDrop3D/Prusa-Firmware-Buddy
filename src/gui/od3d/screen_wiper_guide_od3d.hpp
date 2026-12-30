/// @file
/// OneDrop3D (27/12) : montrer à l'imprimante où est l'essuyeur, pas à pas (page_wiper_guide_od3d.hpp, règles :
/// feature/od3d/wiper_guide_od3d.hpp). La tête s'amène avec la croix de la page, ou à la main moteurs coupés, puis l'imprimante
/// mesure où elle a été posée. Rien n'est gardé avant la dernière étape : quitter laisse l'ancienne place.
#pragma once

#include "page_screen_od3d.hpp"
#include "page_wiper_guide_od3d.hpp"
#include "widgets_od3d.hpp"

namespace od3d {

class ScreenWiperGuide final : public ui::PageScreen {
public:
    ScreenWiperGuide();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    /// Ce que l'imprimante est en train de faire pour l'assistant
    enum class Wait : uint8_t {
        nothing,
        bring, ///< origine si besoin, puis la tête vient devant ; ou va au coin suivant
        release, ///< moteurs X et Y coupés
        measure, ///< cherche la tête posée à la main
        locate, ///< relève la place, pour l'étape en cours
        clean,
    };

    void next();
    void hand();
    void back();
    void finished(); ///< l'action demandée est faite, ou refusée
    void located();
    void keep(); ///< toutes les places relevées : dans les réglages
    void go(wiper_guide::Step s);
    void say(const char *msgid); ///< ce qui ne va pas, à la place du texte de l'étape
    bool send(const char *gcode, Wait what); ///< suivi d'un relevé de place : on sait quand il est fini
    void show();
    void live(); ///< la position, la profondeur, l'anneau

    Header header;
    WiperGuideModel model {};
    ui::Zones<WiperGuideModel::tag_count> zones;
    TabBar tabs;

    wiper_guide::Corners corners {};
    float top = 0, bottom = 0;
    wiper_guide::Step first = wiper_guide::Step::corner1; ///< un préréglage saute ce qu'il sait déjà
    wiper::Point pad {}; ///< sa taille ; 0 : les quatre coins se montrent
    const char *problem = nullptr;
    Wait wait = Wait::nothing;
    uint8_t runs = 0;
    bool by_hand = false; ///< moteurs coupés, la tête se pousse
    const bool prusa, height; ///< brosse de Prusa ; la hauteur se relève
};

} // namespace od3d
