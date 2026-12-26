/// @file
/// OneDrop3D (F22) : écran « Vitesses critiques », ouvert depuis Réglages › Fonctions OneDrop3D.
/// Pour X et Y, une barre par vitesse (20 à 80 mm/s) : énergie vibratoire mesurée à vitesse constante, en orange les
/// vitesses à éviter, listées au-dessus ; Démarrer / Annuler. La mesure est faite par M1993
/// (feature/od3d/speed_map_od3d.hpp) ; l'écran la lance, l'annule et montre ses résultats.
/// Dessiné en page (T107, page_calibrations_od3d.hpp : draw_speed), barres comprises ; « Démarrer » en bas à gauche.
#pragma once

#include "accelerometer_guide_od3d.hpp"
#include "atelier_od3d.hpp"

#include <array>
#include <feature/od3d/speed_map_od3d.hpp>
#include <string_view_utf8.hpp>

namespace od3d {

class ScreenSpeedMap final : public ui::PageScreen {
public:
    ScreenSpeedMap();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void update();
    void show_info();
    void show_values(); ///< vitesses à éviter, au-dessus des barres, et les barres
    void start();

    Header header;
    SpeedModel model {};
    ui::Zone action;
    TabBar tabs;

    std::array<std::array<char, 48>, speed_map::axis_count> axis_notes {};
    std::array<char, 176> note_text {};
    bool pending = false;
    uint16_t runs_at_request = 0;
    uint16_t shown_revision = 0xffff;
    bool shown_running = false;
    bool shown_pending = false;
    speed_map::Status shown_status = speed_map::Status::idle;
    uint8_t shown_axis = 0;
    uint8_t shown_progress = 0xff;
    bool warned_accelerometer = true; ///< ACC-1 : guide déjà montré, ou rien demandé depuis cet écran
    const char *shown_homing = nullptr; ///< accelerometer_homing_text() affiché
    AccelerometerMotorHold motor_hold; ///< moteurs tenus tant que l'écran est ouvert (jamais d'origine accéléromètre fixé)
};

} // namespace od3d
