/// @file
/// OneDrop3D (T110) : Réglages › Écran › « Changement de page » : Éclair (écran éteint pendant le dessin d'une nouvelle
/// page, transition_od3d.hpp) ou Directe (la page se peint à l'écran, comme avant). Implémenté dans transition_od3d.cpp
#pragma once

#include <WindowMenuSwitch.hpp>

namespace od3d {

class MI_TRANSITION final : public MenuItemSwitch {
public:
    MI_TRANSITION();

protected:
    bool on_item_selected(const OnItemSelectedArgs &args) override;
};

} // namespace od3d
