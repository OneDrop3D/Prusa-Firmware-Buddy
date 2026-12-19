/// @file
/// OneDrop3D (T96, D3) : les LED de couleur aux couleurs du thème, au repos seulement (Réglages › Écran › Thème).
///
/// Sur la CORE One (xBuddy + carte d'extension), seules deux LED sont en couleur : la barre d'état sous l'écran (LED RGB)
/// et le bandeau sous le plateau (RGBW, branché sur la carte d'extension), qui recopie la barre d'état. La barre
/// principale de la chambre est blanche seulement (une voie PWM) : elle ne peut pas prendre une couleur.
/// Prusa garde la main : terminé (vert), avertissement (jaune), erreur (rouge), et ses réglages (LED d'état coupées, veille,
/// atténuation). Le thème ne remplace que l'état « repos », éteint chez Prusa ; pendant une chauffe, une opération du
/// filament et l'impression, la barre a ses propres couleurs (led_bar_od3d.hpp, « Animations de la barre »).
#pragma once

#include <atomic>
#include <cstdint>

namespace od3d::theme_leds {

/// Couleur du thème en place (0xRRGGBB), mise par l'interface à chaque changement de thème
inline std::atomic<uint32_t> color = 0;

/// Couleur à montrer au repos, atténuée par brightness (0 à 255) ; 0 : rien (réglage coupé)
constexpr uint32_t at_rest(bool enabled, uint32_t rgb, uint8_t brightness) {
    if (!enabled) {
        return 0;
    }
    const auto scale = [&](int shift) { return ((rgb >> shift & 0xFF) * brightness / 255) << shift; };
    return scale(16) | scale(8) | scale(0);
}

static_assert(at_rest(true, 0xFF8040, 128) == 0x804020 && at_rest(false, 0xFF8040, 255) == 0 && at_rest(true, 0xFF8040, 255) == 0xFF8040);

} // namespace od3d::theme_leds
