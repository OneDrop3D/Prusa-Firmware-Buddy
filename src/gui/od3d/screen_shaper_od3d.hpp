/// @file
/// OneDrop3D (18/12) : courbes de l'input shaper (M1959), en direct depuis la tuile de l'étape en cours de l'assistant de
/// calibration, puis depuis celle du bilan. Par axe : le filtre en place, celui d'avant, la réponse de 30 à 99 Hz. Même
/// page que l'amortissement (draw_damping).
#pragma once

#include "screen_damping_od3d.hpp" // DampingCurves

#include <array>

namespace od3d {

class ScreenShaper final : public ui::PageScreen {
public:
    ScreenShaper();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void update();

    // Ordre de construction = ordre de la molette
    Header header;
    DampingModel model {};
    ui::Zone action; ///< « Annuler » pendant la mesure de la série (CAL-10)
    ui::Zone close;
    DampingCurves curves;
    TabBar tabs;

    std::array<std::array<char, 24>, 2> value_buf {}, sub_buf {};
    std::array<char, 16> range_buf {};
    std::array<char, 176> note_text {};
    bool cancel_shown = true; ///< à la construction : le premier update() cache « Annuler » si rien ne tourne
    uint16_t shown = 0xffff; ///< points des deux axes et série en cours affichés
};

} // namespace od3d
