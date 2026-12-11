/// @file
/// OneDrop3D (T105, PLAN_2026-12-10_interface.md §3.7 ; plan « affichage » §5.1, §5.2) : plus de fenêtre plein écran
/// pour une étape d'une opération du filament (chargement, retrait, changement, MMU compris).
/// - Le bandeau d'état (ui::status_band) dit l'action en cours et son étape, avec « Annuler » ; jaune quand Prusa attend
///   une réponse ; rouge quand une action a échoué, jusqu'à ce qu'on le referme ou que la même action réussisse.
///   status_now() le remplit depuis op_status ; il est dans l'en-tête de tous les écrans, et sur l'écran Impression.
/// - Une question de Prusa ouvre une feuille courte (QuestionSheet), avec son bip ; refermée sans réponse, le bandeau la
///   garde jaune et la rouvre au toucher. Elle n'est pas bloquante : DialogHandler (FSMLoadUnloadDef) la construit dans
///   la place des dialogues des machines à états, sur l'écran courant, et la suit d'un écran à l'autre.
/// - Une erreur qui demande un geste garde son plein écran (ScreenLoadUnload), qui nomme l'action échouée.
/// Les réponses envoyées sont celles des boutons de l'ancienne fenêtre : rien ne change du côté de l'imprimante.
#pragma once

#include "page_screen_od3d.hpp"
#include "page_status_od3d.hpp"

#include <array>
#include <common/fsm_base_types.hpp>
#include <cstdint>
#include <fsm/filament_change_phases.hpp>

namespace od3d {

/// Le bandeau d'état maintenant (sauf spin, à l'écran) : busy, ask ou failed ; none sans opération ni échec
void status_now(ui::Status &out);

/// Le bandeau a été touché (ou cliqué) : une question rouvre sa feuille ; un échec ouvre la feuille de l'échec
/// (bloquante : Réessayer, Fermer) ; une étape : rien (son « Annuler » est une autre cible)
void status_touched();

/// La feuille d'une question de Prusa, ou d'une phase où il appelle l'utilisateur (« Assurez-vous que le filament est
/// inséré ») : la consigne entière, les réponses de la phase (la première qui n'est pas « Stop » en accent). Elle se
/// referme seule quand la phase change.
class QuestionSheet final : public ui::Sheet {
public:
    explicit QuestionSheet(uint16_t phase);

    const uint16_t phase;
    bool dismissed = false; ///< refermée sans réponse : DialogHandler la détruit au tour suivant, hors de ses événements

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;
    void draw() override;
    void on_dismiss() override;

private:
    StatusSheetModel model;
    std::array<Response, 3> responses {};
    uint8_t serial; ///< op_status::serial() du titre : l'action se précise un passage après la phase
    ui::Zone zones[3];
};

namespace question {
    /// DialogHandler (FSMLoadUnloadDef), à chaque changement de la machine et à chaque tour : la feuille ouverte quand la
    /// phase pose une question, refermée sinon ; reprise sur le nouvel écran quand le sien est fermé. place : la place des
    /// dialogues des machines, libre tant que Load_unload est la machine du dessus
    void follow(uint8_t *place, uint16_t phase);
    template <size_t N>
    void follow(std::array<uint8_t, N> &place, uint16_t phase) {
        static_assert(N >= sizeof(QuestionSheet));
        follow(place.data(), phase);
    }

    /// La machine se ferme ou passe sous une autre : plus de feuille
    void close();
} // namespace question

} // namespace od3d
