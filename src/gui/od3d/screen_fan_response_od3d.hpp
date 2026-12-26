/// @file
/// OneDrop3D (N3) : écran « Réponse du ventilateur », ouvert depuis Réglages › Fonctions OneDrop3D (et par
/// l'assistant de calibration). Régime du ventilateur pièce en direct pendant M2001 (créneaux de 50 ms), temps de
/// montée mesuré et avance du ventilateur (F26) appliquée (feature/od3d/fan_response_od3d.hpp).
/// Dessiné en page (T107, page_calibrations_od3d.hpp : draw_fan) ; la courbe est une fenêtre directe dans son puits.
#pragma once

#include "accelerometer_guide_od3d.hpp"
#include "atelier_od3d.hpp"

#include <array>
#include <feature/od3d/fan_response_od3d.hpp>
#include <string_view_utf8.hpp>

namespace od3d {

/// CALIB-17 : un seul avancement pour M2001 V (le temps de montée, ~8 s, puis les vibrations des ventilateurs, ~1 min) :
/// ni retour de 100 à 0 % entre les deux, ni 100 % figé pendant les vibrations. vibrations_follow : les vibrations
/// suivront le temps de montée (série de l'assistant, accéléromètre déclaré) ; M2001 seul (son écran) : faux
uint8_t fan_measure_percent(bool vibrations_follow);

/// Régime par créneau, la commande et le seuil de 90 % (trait plein), redessinés d'un bloc
class FanResponseCurve final : public window_t {
public:
    FanResponseCurve(window_t *parent, Rect16 rect);

protected:
    void unconditionalDraw() override;
};

class ScreenFanResponse final : public ui::PageScreen {
public:
    ScreenFanResponse();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void update();
    void show_values();
    void show_info();
    void start();

    // Ordre de construction = ordre de la molette
    Header header;
    FanModel model {};
    ui::Zone action;
    FanResponseCurve curve;
    TabBar tabs;

    std::array<char, 16> rise_buf {}, lead_buf {}, rpm_buf {}, range_buf {};
    std::array<char, 160> note_text {};
    bool pending = false;
    uint16_t runs_at_request = 0;
    uint8_t shown_bins = 0xff;
    bool shown_running = false;
    bool shown_pending = false;
    fan_response::Status shown_status = fan_response::Status::idle;
    uint8_t shown_progress = 0xff;
};

} // namespace od3d
