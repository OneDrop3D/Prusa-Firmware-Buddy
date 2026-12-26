/// @file
/// OneDrop3D (interface G, UI-10) : le « Patientez » de la machine à états Wait de Prusa (origine G28, nettoyage de la
/// buse et palpage G29), qui couvrait tout l'écran sous l'en-tête (retour de l'utilisateur, 22/11). 25/12 : la même feuille
/// que l'étape d'un chargement (page_status_od3d.hpp), avec le message d'état de Prusa. « Continuer en arrière-plan », ou un
/// geste qui ferme une feuille, le réduit dans la pastille de l'en-tête (island_od3d.hpp) : la machine continue, toucher la
/// pastille le rouvre. Pendant nos processus (mesure du PA...), il ne s'ouvre pas du tout (DialogHandler.cpp) : la pastille
/// montre le processus, son écran montre l'étape.
#pragma once

#include "page_screen_od3d.hpp"
#include "page_status_od3d.hpp"

#include <common/fsm_base_types.hpp>

namespace od3d {

class DialogWait final : public ui::Sheet {
public:
    explicit DialogWait(fsm::BaseData data); ///< Wait n'a qu'une phase, sans données : le message d'état

protected:
    void draw() override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;
    void on_dismiss() override;

private:
    void update(); ///< le message de Prusa et l'anneau

    StatusSheetModel model {};
    ui::Zone background; ///< « Continuer en arrière-plan »
};

} // namespace od3d
