/// @file
/// OneDrop3D (F1, interface G ; T105) : l'écran d'une erreur qui demande un geste pendant une opération du filament (erreur
/// du MMU, filament coincé, obstruction au chargement, calibration du filament de l'INDX). Il prend la place de
/// ScreenFilamentChange (Prusa) pour la machine à états Load_unload, sans changer la machine : mêmes erreurs, mêmes
/// réponses, mêmes boutons. Il nomme l'action échouée (« Pendant : Chargement 2 · Insertion »).
/// Les étapes et les questions n'ont plus de fenêtre (T105) : le bandeau d'état de l'en-tête et une feuille courte
/// (status_sheet_od3d.hpp). DialogHandler (FSMLoadUnloadDef) ouvre cet écran pendant l'erreur et le ferme après.
/// Pas d'onglets, pas de retour : une erreur qui demande un geste garde tout l'écran. Dessiné d'un seul flux
/// (page_status_od3d.hpp) ; ce n'est pas un od3d::Screen (pas de reconstruction au changement de thème).
#pragma once

#include "page_screen_od3d.hpp"
#include "page_status_od3d.hpp"

#include <array>
#include <common/fsm_base_types.hpp>
#include <fsm/filament_change_phases.hpp>
#include <screen.hpp>

namespace od3d {

class ScreenLoadUnload final : public screen_t, public ui::Targets {
public:
    ScreenLoadUnload();

    /// Nouvelle phase ou nouvelles données de la machine à états (DialogHandler)
    void Change(fsm::BaseData data);

    void InitState(screen_init_variant var) override;
    screen_init_variant GetCurrentState() const override;

protected:
    void draw() override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void enter_phase();
    void update_during(); ///< « Pendant : action · étape », depuis op_status (il suit la machine à 50 ms près)
    void update_selector(); ///< les flèches du sélecteur : là s'il peut bouger
    void respond(Response response); ///< envoyée, et montrée tout de suite : boutons éteints, « Démarrage... »

    fsm::BaseData data;
    bool has_data = false;
    PhasesLoadUnload phase = PhasesLoadUnload::initial;
    uint8_t shown_serial = 0; ///< op_status::serial() de « Pendant : … » à l'écran
    uint32_t answered_ms = 0; ///< quand la réponse est partie (model.answered)
    std::array<Response, 3> responses {};
    LoadErrorModel model {};

    Header header; ///< en premier : l'ordre de la molette ; températures en direct, sans bandeau (cet écran le dit)
    ui::Zones<LoadErrorModel::arrow + 2> zones; ///< les boutons, puis les deux flèches du sélecteur
};

} // namespace od3d
