/// @file
/// OneDrop3D (F33) : écran « Amortissement des axes », ouvert depuis Réglages › Fonctions OneDrop3D.
/// Pour X et Y : fréquence du pic, amortissement ζ (« zeta ») et facteur Q mesurés par M1997
/// (feature/od3d/damping_od3d.hpp), courbes de résonance en direct, et l'amortissement actuel de l'input shaper.
/// Une bonne mesure lancée d'ici s'applique seule, comme celles de la dilatation et de l'input shaper : ζ dans la configuration
/// de l'input shaper de Prusa (comme son menu : config_store puis M9200) ; « Valeur Prusa » remet sa valeur d'origine (0,1),
/// « Appliquer » la mesure qui ne l'est pas (celle de l'assistant, ou après « Valeur Prusa »).
/// Dessiné en page (T107, page_calibrations_od3d.hpp : draw_damping) ; les courbes sont une fenêtre directe.
#pragma once

#include "accelerometer_guide_od3d.hpp"
#include "atelier_od3d.hpp"

#include <array>
#include <feature/od3d/damping_od3d.hpp>
#include <span>
#include <string_view_utf8.hpp>

namespace od3d {

/// Courbes de résonance de X et Y, redessinées d'un bloc (sans clignotement) dans le puits de la page
class DampingCurves final : public window_t {
public:
    struct Curve {
        std::span<const float> values; ///< tous les points du balayage
        size_t valid; ///< déjà mesurés
    };
    using Source = Curve (*)(uint8_t axis);

    DampingCurves(window_t *parent, Rect16 rect, Source source);

protected:
    void unconditionalDraw() override;

private:
    Source source;
};

class ScreenDamping final : public ui::PageScreen {
public:
    ScreenDamping();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void update();
    void show_values();
    void show_info();
    void start();
    void apply(bool measured); ///< ζ mesurés (axes valables) ou valeur de Prusa sur X et Y

    // Ordre de construction = ordre de la molette
    Header header;
    DampingModel model {};
    ui::Zone action;
    ui::Zone apply_button;
    ui::Zone prusa_button;
    DampingCurves curves;
    TabBar tabs;

    std::array<std::array<char, 24>, damping::axis_count> label_buf {}, value_buf {}, sub_buf {};
    std::array<char, 16> range_buf {};
    std::array<char, 176> note_text {};
    bool pending = false;
    static inline bool started_here = false; ///< la mesure a été lancée de cet écran, même fermé depuis : bonne, elle s'appliquera seule
    uint16_t runs_at_request = 0;
    uint16_t shown_revision = 0xffff;
    bool shown_running = false;
    bool shown_pending = false;
    damping::Status shown_status = damping::Status::idle;
    uint8_t shown_axis = 0;
    uint8_t shown_progress = 0xff;
    bool shown_calibrating = false;
    bool warned_accelerometer = true; ///< ACC-1 : guide déjà montré, ou rien demandé depuis cet écran
    const char *shown_homing = nullptr; ///< accelerometer_homing_text() affiché
    AccelerometerMotorHold motor_hold; ///< moteurs tenus tant que l'écran est ouvert (jamais d'origine accéléromètre fixé)
};

} // namespace od3d
