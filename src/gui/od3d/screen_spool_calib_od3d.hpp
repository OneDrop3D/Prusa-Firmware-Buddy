/// @file
/// OneDrop3D (F6) : écran « Emplacement n · Temp. min. », frère de l'écran PA (ouvert par son bouton « Temp. min. »).
/// Température minimale mesurée, courbe de force de la dernière mesure avec le seuil, « Temp. min. » (M1996),
/// « Annuler » / « Effacer » et courbes sur la clé.
#pragma once

#include "atelier_od3d.hpp"
#include "page_spool_calib_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <utility>
#include <feature/od3d/spool_calib_od3d.hpp>

namespace od3d {

/// Ouvre l'écran des calibrations de la bobine de l'emplacement (0 à 4)
void open_spool_calib(uint8_t slot);

/// La raison d'un échec de la température minimale : son écran, et le bilan de l'assistant (CALIB-3)
string_view_utf8 spool_calib_error_text(calib::Error e);

/// Courbe de force de la dernière mesure de l'emplacement : fenêtre directe dans le puits de la page
/// (spool_calib_page::curve), cachée sans courbe (la page dit « Pas encore de courbe »)
class SpoolCalibGraph : public window_t {
public:
    SpoolCalibGraph(window_t *parent, Rect16 rect, uint8_t slot);

protected:
    void unconditionalDraw() override;

private:
    uint8_t slot;
};

/// Au gabarit « écran de mesure » (page_spool_calib_od3d.hpp, T106)
class ScreenSpoolCalib final : public ui::PageScreen {
public:
    explicit ScreenSpoolCalib(uint8_t slot);

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    ScreenSpoolCalib(uint8_t slot, std::index_sequence<I...>);

    void update(); ///< état de la mesure, boutons actifs, texte
    void show_toggles();
    void show_note();
    void show_values(); ///< la carte et le titre de la courbe
    void enable(uint8_t tag, bool on, const char *reason = nullptr); ///< reason : pourquoi elle est éteinte (ui::Zone::enable)
    void measure();

    uint8_t slot;
    StringViewUtf8Parameters<4> title_params; ///< avant l'en-tête, qui garde le titre formaté
    Header header;
    SpoolCalibModel model;
    ui::Zone zones[SpoolCalibModel::tag_count];
    SpoolCalibGraph graph; ///< après les cibles : peinte après le flux de la page
    TabBar tabs;

    bool pending = false; ///< M1996 envoyé, pas encore commencé
    uint16_t runs_at_request = 0;
    bool shown_running = false;
    bool shown_pending = false;
    bool second_cancels = false; ///< l'action (« Temp. min. ») montre « Annuler » (DESIGN-32)
    bool shown_other = false; ///< measure_running() : la nôtre ou une autre (n° 111)
    calib::Status shown {};
    uint16_t shown_runs = 0;
};

} // namespace od3d
