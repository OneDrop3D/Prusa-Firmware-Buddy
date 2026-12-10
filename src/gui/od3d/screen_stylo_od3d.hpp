/// @file
/// OneDrop3D : mode stylo, écran provisoire du guide (E1 à E12, refus R5 à R9 ; phase 1). Il montre l'étape de
/// feature/od3d/stylo_od3d.hpp et lui envoie les boutons et les pas ; Marlin fait les déplacements. Il s'ouvre et se
/// ferme seul (stylo_gui::step, boucle de l'interface). Les écrans définitifs viennent en phase 2.
#pragma once

#include <option/has_od3d_stylo.h>

#if HAS_OD3D_STYLO()

    #include "atelier_od3d.hpp" // Button
    #include "widgets_od3d.hpp"

    #include <feature/od3d/stylo_od3d.hpp>

    #include <array>
    #include <climits>

namespace od3d {

class ScreenStylo final : public Screen {
public:
    ScreenStylo();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void update();
    void update_reglages(); ///< libellés du mode de calage et du seuil (F1b)

    Header header;
    window_text_t info;
    Button x_moins, y_plus, y_moins, x_plus, z_plus, z_moins, pas;
    Button calage, seuil_moins, seuil_plus; ///< E6 : mode de calage, seuil du capteur
    window_text_t seuil, force; ///< seuil (E6), force sur la pointe (calages)
    Button arret, second, principal;
    std::array<char, 256> texte {};
    std::array<char, 24> texte_seuil {};
    std::array<char, 24> texte_force {};
    stylo::Vue montree {};
    int16_t force_montree = INT16_MIN;
    bool premiere = true;
};

} // namespace od3d

namespace od3d::stylo_gui {
/// Boucle de l'interface (gui.cpp) : ouvre l'écran quand le guide attend l'utilisateur, le ferme ensuite
void step();
} // namespace od3d::stylo_gui

#else

namespace od3d::stylo_gui {
inline void step() {}
} // namespace od3d::stylo_gui

#endif
