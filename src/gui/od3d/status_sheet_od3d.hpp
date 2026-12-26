/// @file
/// OneDrop3D (T105, PLAN_2026-12-10_interface.md §3.7 ; plan « affichage » §5.1, §5.2) : plus de fenêtre plein écran
/// pour une étape d'une opération du filament (chargement, retrait, changement, MMU compris).
/// - Le bandeau d'état (ui::status_band) dit l'action en cours et son étape ; jaune quand Prusa attend une réponse ; rouge
///   quand une action a échoué, jusqu'à ce qu'on le referme ou que la même action réussisse. status_now() le remplit depuis
///   op_status ; il est dans l'en-tête de tous les écrans, et sur l'écran Impression. Le toucher ouvre sa feuille.
/// - La feuille de l'opération (OperationSheet) : l'étape en cours, « Arrêter » et « Masquer », ou une question de Prusa et ses
///   réponses, avec son bip. 19/12 (« la fenêtre a disparu, je n'ai pas pu y accéder », « le bouton d'annulation est toujours
///   compliqué ») : elle s'ouvre seule pour une opération lancée depuis nos écrans et après une erreur, hors impression ;
///   masquée, le bandeau la rouvre au toucher ou à la molette. Elle n'est pas bloquante : DialogHandler (FSMLoadUnloadDef) la
///   construit dans la place des dialogues des machines à états, sur l'écran courant, et la suit d'un écran à l'autre.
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

/// Le bandeau a été touché (ou cliqué) : l'étape en cours ou une question rouvre sa feuille ; un échec ouvre la sienne
/// (bloquante : Réessayer, Fermer)
void status_touched();

/// L'opération en cours. Une étape : son nom, son avancement, « Arrêter » (éteint quand l'étape ne s'arrête pas) et
/// « Masquer ». Une question de Prusa, ou une phase où il appelle l'utilisateur (« Assurez-vous que le filament est inséré ») :
/// la consigne entière, les réponses de la phase (la première qui n'est pas « Stop » en accent)
class OperationSheet final : public ui::Sheet {
public:
    /// on_cancel : ouverte par l'utilisateur, la molette part sur « Arrêter » ; ouverte seule, sur « Masquer »
    OperationSheet(uint16_t phase, bool on_cancel);

    /// Nouvelle phase : seul ce qui change est repeint
    void set_phase(uint16_t phase);

    /// NAV-17 : rattachée à un nouvel écran, elle reprend le focus (sans lui, window_frame_t ignore ses boutons)
    void take_focus();

    uint16_t phase;
    bool dismissed = false; ///< refermée sans réponse : DialogHandler la détruit au tour suivant, hors de ses événements

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;
    void draw() override;
    void on_dismiss() override;

private:
    StatusSheetModel read(); ///< la phase maintenant ; réponse envoyée : boutons éteints
    void show(const StatusSheetModel &next); ///< marque ce qui change, place les boutons
    /// La cible d'office : une étape, « Masquer » (on_cancel : « Arrêter » s'il est actif) ; une question, sa première
    /// réponse qui n'est pas « Stop » (NAV-19 : un clic réflexe n'annule pas)
    uint8_t default_button(bool on_cancel) const;

    StatusSheetModel model {};
    std::array<Response, 3> responses {}; ///< d'une question
    uint8_t serial; ///< op_status::serial() de ce qui est montré
    uint32_t spin_ms = 0;
    uint32_t asked_ms = 0; ///< la question est apparue à la place d'une étape
    uint32_t answered_ms = 0; ///< réponse envoyée, Prusa n'est pas encore passé à la suite ; 0 : aucune
    ui::Zones<3> zones;
};

namespace operation {
    /// DialogHandler (FSMLoadUnloadDef) : la machine s'ouvre ; ours : lancée depuis nos écrans (l'atelier)
    void begin(bool ours);

    /// Une erreur du MMU a pris l'écran : la feuille suivra la reprise
    void after_error();

    /// À chaque changement de la machine et à chaque tour : la feuille ouverte si la phase pose une question ou si l'étape est
    /// demandée, refermée sinon ; reprise sur le nouvel écran quand le sien est fermé. place : la place des dialogues des
    /// machines, libre tant que Load_unload est la machine du dessus
    void follow(uint8_t *place, uint16_t phase);
    template <size_t N>
    void follow(std::array<uint8_t, N> &place, uint16_t phase) {
        static_assert(N >= sizeof(OperationSheet));
        follow(place.data(), phase);
    }

    /// La feuille est ouverte : elle répète ce que dit le bandeau
    bool shown();

    /// Plus de feuille : une erreur, ou la machine passe sous une autre
    void close();

    /// La machine se ferme
    void end();
} // namespace operation

} // namespace od3d
