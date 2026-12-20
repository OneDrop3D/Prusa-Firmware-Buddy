/// @file
/// OneDrop3D (18/12, « ce serait bien d'avoir des graphiques pour les nouveautés ») : réponse mesurée par M1959 (input
/// shaper), par axe et par fréquence, pour la tracer en direct puis au bilan (gui/od3d/screen_shaper_od3d.hpp). Gardée
/// jusqu'au redémarrage. Écrite par Marlin, lue par l'interface, comme damping::last().
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace od3d::shaper_curve {

inline constexpr int start_hz = 30; ///< balayage de M1959 (vérifié dans M1959_note_results_od3d.inc)
inline constexpr size_t points = 70; ///< un par hertz

struct Axis {
    std::array<float, points> gain2 {}; ///< gain² mesuré à start_hz + i
    std::atomic<uint8_t> count = 0; ///< points déjà mesurés
};
inline std::array<Axis, 2> axes; ///< X, Y

/// Au départ d'une mesure : les courbes de la précédente ne s'affichent plus (CAL-11)
inline void forget() {
    axes[0].count = 0;
    axes[1].count = 0;
}

/// Fil de Marlin, à chaque fréquence ; le premier point de X commence une nouvelle mesure
inline void add(uint8_t axis, size_t i, float gain2) {
    if (i == 0 && axis == 0) {
        axes[1].count = 0;
    }
    axes[axis].gain2[i] = gain2;
    axes[axis].count = uint8_t(i + 1); // en dernier : l'interface ne lit que les points comptés
}

} // namespace od3d::shaper_curve
