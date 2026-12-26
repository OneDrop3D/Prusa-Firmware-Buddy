/// @file
/// OneDrop3D (M2003) : écran « Dilatation de la buse », ouvert depuis Réglages › Fonctions OneDrop3D › Température de la
/// buse, et par l'assistant de calibration pendant son étape. En direct : z du centre du plateau à chaque palier (aller
/// en orange, retour en bleu), la droite qui passe au mieux et celle de Prusa ; à gauche la pente, celle de Prusa et
/// l'écart à 250 °C. « Valeur Prusa » remet le modèle de Prusa pour la buse réglée (M2003 R).
/// Dessiné en page (T107, page_calibrations_od3d.hpp : draw_expansion) ; le graphique est une fenêtre directe.
#pragma once

#include "accelerometer_guide_od3d.hpp"
#include "atelier_od3d.hpp"

#include <array>

#include <feature/od3d/nozzle_expansion_od3d.hpp>
#include <string_view_utf8.hpp>

namespace od3d {

/// Résultat d'une mesure (N_, à traduire) ; idle : ce que fait la mesure. Écran de la mesure et bilan de l'assistant.
const char *nozzle_expansion_result_text(nozzle_expansion::Status status);

/// Points des paliers et droites, redessinés d'un bloc dans le puits de la page
class ExpansionChart final : public window_t {
public:
    ExpansionChart(window_t *parent, Rect16 rect);

protected:
    void unconditionalDraw() override;
};

class ScreenNozzleExpansion final : public ui::PageScreen {
public:
    ScreenNozzleExpansion();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void update();
    void show_values();
    void show_info();
    void start();

    // Ordre de construction = ordre de la molette
    Header header;
    ExpansionModel model {};
    ui::Zone action;
    ui::Zone prusa_button;
    ExpansionChart chart;
    TabBar tabs;

    std::array<char, 24> title_buf {}, slope_buf {}, prusa_buf {}, at_250_buf {}, spread_buf {};
    std::array<char, 176> note_text {};
    bool pending = false;
    uint16_t runs_at_request = 0;
    uint16_t shown_revision = 0xffff;
    bool shown_running = false;
    bool shown_other = false; ///< measure_running() : la nôtre ou une autre (n° 111)
    bool shown_pending = false;
    nozzle_expansion::Status shown_status = nozzle_expansion::Status::idle;
    uint8_t shown_progress = 0xff;
    float shown_slope = 0.f; ///< pente utilisée : le panneau change après « Valeur Prusa »
};

} // namespace od3d
