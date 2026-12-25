/// @file
/// OneDrop3D (F4) : écran « Emplacement n · PA », ouvert par la puce « PA » de la fiche d'une bobine. Valeur mesurée
/// (ou choisie) et confiance, courbe de force de la dernière mesure (forme moyenne d'un créneau au K le plus bas, au
/// meilleur K et au K le plus haut, avec la commande), « Démarrer » (M1994, en un clic : la bobine est chargée si elle
/// n'est pas dans la buse, puis motif imprimé à l'avant du plateau, feature/od3d/pa_od3d.hpp) et « Annuler », « Oublier ce PA », réglage général « le PA de l'imprimante prime » et
/// « Choisir la ligne » : repli visuel, l'utilisateur choisit lui-même la ligne la plus régulière du motif (écran
/// ScreenPaLines). « Essai court » / « Essai long » : motif de la mesure en un clic (F4-b, réglage commun avec Fonctions
/// OneDrop3D). « Température min » ouvre l'écran frère des autres calibrations de la bobine (F5, F6 :
/// screen_spool_calib_od3d.hpp), où se règle aussi l'export des courbes sur la clé (commun).
/// Dessinés en page (T107, page_calibrations_od3d.hpp : draw_pa, draw_pa_lines) ; la courbe est une fenêtre directe.
/// « Démarrer » devient « Annuler » pendant la mesure.
#pragma once

#include "accelerometer_guide_od3d.hpp"
#include "atelier_od3d.hpp"

#include <array>
#include <utility>
#include <feature/od3d/pa_od3d.hpp>
#include <string_view_utf8.hpp>
#include <utils/string_builder.hpp>

namespace od3d {

/// Ouvre l'écran PA de l'emplacement (0 à 4) ; start : « Calibrer le PA » (fiche de la bobine), la mesure est proposée
/// dès l'ouverture
void open_pa(uint8_t slot, bool start = false);

/// Étape d'une mesure du PA en cours (écran PA, et écran Impression pendant la mesure automatique)
void pa_progress(StringBuilder &sb, const pa::Status &status);

/// La raison d'un échec de la mesure (st.phase == failed) et son ton : son écran, et le bilan de l'assistant (CALIB-3) ;
/// params garde le K trouvé de « K hors plage » et « Incertain »
string_view_utf8 pa_error_text(const pa::Status &st, StringViewUtf8ParamBase &params, style::Tone &tone);

/// Courbes des mesures exportées sur la clé (F4, F5, F6) : choix commun, gardé jusqu'au redémarrage
bool usb_curves();
void set_usb_curves(bool set);

/// Courbe de force de la dernière mesure de l'emplacement, dans le puits de la page (cachée sans courbe)
class PaGraph : public window_t {
public:
    PaGraph(window_t *parent, Rect16 rect, uint8_t slot);

protected:
    void unconditionalDraw() override;

private:
    uint8_t slot;
};

class ScreenPa final : public ui::PageScreen {
public:
    explicit ScreenPa(uint8_t slot);

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void update(); ///< état de la mesure, boutons actifs, texte
    void show_values(); ///< K, confiance, bobine, alerte, légende de la courbe
    void show_toggles();
    void show_note();
    void measure();

    uint8_t slot;
    StringViewUtf8Parameters<4> title_params; ///< avant l'en-tête, qui garde le titre formaté
    Header header;
    PaModel model;
    ui::Zone wins; ///< « PA de l'imprimante » : le réglage général
    ui::Zone pattern; ///< « Essai court » / « Essai long » : motif de la mesure en un clic
    ui::Zone lines; ///< « Choisir la ligne » : choix à l'œil sur le dernier motif imprimé
    ui::Zone action; ///< « Démarrer », « Annuler » pendant la mesure
    ui::Zone calib; ///< « Température min » : écran des autres calibrations de la bobine (F5, F6)
    ui::Zone clear; ///< « Oublier ce PA » : le repli, en dernière colonne comme « Valeur Prusa »
    PaGraph graph;
    TabBar tabs;

    std::array<char, 16> k_text {}; ///< le K, « À mesurer » ou « Non mesuré »
    std::array<char, 24> sub_text {}, spool_text {};
    std::array<char, 32> alert_text {}; ///< TEST-1 : 17 caractères au plus (le panneau), accents compris
    std::array<std::array<char, 24>, 3> legend_text {};
    std::array<char, 144> note_text {};
    bool pending = false; ///< M1994 envoyé, pas encore commencé
    uint16_t runs_at_request = 0;
    bool shown_running = false;
    bool shown_other = false; ///< measure_running() : la nôtre ou une autre (n° 111)
    bool shown_pending = false;
    pa::Status shown {};
    uint16_t shown_runs = 0;
};

/// « Choisir la ligne » : les lignes du dernier motif de l'emplacement dans leur ordre sur le plateau (1 à l'avant), avec
/// leur K ; toucher (ou cliquer) une ligne enregistre son K pour l'emplacement après confirmation, comme le test PA
/// d'Orca. La ligne du K enregistré est en surbrillance.
class ScreenPaLines final : public ui::PageScreen {
public:
    explicit ScreenPaLines(uint8_t slot);

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    ScreenPaLines(uint8_t slot, std::index_sequence<I...>);

    void choose(uint8_t index);

    uint8_t slot;
    StringViewUtf8Parameters<4> title_params;
    Header header;
    PaLinesModel model;
    ui::Zone zones[PaLinesModel::max_lines];
    TabBar tabs;
    std::array<char, 176> help_text {};
    std::array<std::array<char, 20>, PaLinesModel::max_lines> line_text {};
};

} // namespace od3d
