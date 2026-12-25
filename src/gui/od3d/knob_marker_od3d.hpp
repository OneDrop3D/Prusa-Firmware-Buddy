/// @file
/// OneDrop3D (19/12, « après une ou deux minutes, le bloc gris de la molette devrait disparaître ; si on la retourne, il
/// réapparaît au même endroit ; l'écran tactile ne le fait pas bouger ») : le repère de la molette sur nos pages (PageScreen,
/// leur en-tête et leurs onglets). Éteint, l'élément garde le focus : le premier geste de la molette le rallume et ne fait rien
/// d'autre ; un toucher agit sans déplacer le repère (PageScreen::windowEvent). Les listes, les feuilles et les écrans de
/// Prusa gardent le leur allumé.
/// 25/12 (« pourquoi la 3 est grise ») : plus clair veut dire molette, rien d'autre. Éteint au démarrage et dès qu'un doigt se
/// pose ; seule la molette le rallume.
#pragma once

#include <cstdint>
#include <utility>

enum class BtnState_t : uint8_t; // window_types.hpp

namespace od3d::knob_marker {

class Marker {
public:
    static constexpr uint32_t hide_ms = 90'000;

    constexpr bool shown() const { return on; }

    /// Un geste de la molette ; vrai : le repère était éteint, il se rallume
    constexpr bool wake(uint32_t now_ms) {
        last_ms = now_ms;
        return !std::exchange(on, true);
    }

    /// À chaque tour de l'interface ; vrai : il vient de s'éteindre
    constexpr bool step(uint32_t now_ms) {
        return on && now_ms - last_ms >= hide_ms && std::exchange(on, false);
    }

    /// Un doigt se pose ; vrai : il vient de s'éteindre
    constexpr bool touch() { return std::exchange(on, false); }

private:
    uint32_t last_ms = 0;
    bool on = false;
};

/// Éteint, sur la page à l'écran : ce qui prend le focus ne se montre pas
bool hidden();

/// La page à l'écran suit le repère (pas une liste, ni sous une feuille ou un dialogue)
void gui_step();

/// Un doigt se pose sur l'écran : le repère s'éteint
void touch();

/// Rallumé avec l'écran, par le geste qui réveille l'imprimante
void light();

/// Molette et bouton, avant l'interface : le geste qui rallume le repère est avalé ; un appui long agit toujours
void filter(int32_t &encoder_diff, bool &is_btn, BtnState_t btn);

} // namespace od3d::knob_marker
