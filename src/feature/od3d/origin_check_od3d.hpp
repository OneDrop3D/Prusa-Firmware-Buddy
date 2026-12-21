/// @file
/// OneDrop3D (T234) : mode Soigné, origine X/Y vérifiée toutes les 20 couches pendant l'impression (M2032).
///
/// La tête se lève, va au coin de l'origine et y refait la mesure fine de Prusa (corexy_home_refine) : pas de G28, qui tape
/// les butées et, s'il échoue, attend une réponse à l'écran. La mesure compte en cycles entiers des moteurs (0,4 mm au
/// moins en X et Y) : sans pas perdu, elle retombe sur la même place. Un décalage n'est corrigé que si une seconde mesure
/// le voit aussi ; sinon la position ne change pas.
/// shortcut: un décalage de plus de quelques mm sort de la portée de la mesure et n'est pas corrigé ; la détection de choc
/// de Prusa voit ceux-là. Un G28 complet, si le bilan (OD3D_PLAN.CSV, origin_failed) en montre.
#pragma once

#include <cmath>
#include <cstdint>
#include <optional>

namespace od3d::origin_check {

inline constexpr uint16_t every_layers = 20;

// ---- Partie pure (tests/unit/feature/od3d/origin_check_test.cpp) ----

struct Shift {
    float x, y; ///< [mm]
};

/// Sous le plus petit vrai décalage (0,4 mm), au-dessus de l'arrondi au pas (0,01 mm)
inline constexpr float noise_mm = 0.1f;

inline bool same(const Shift &a, const Shift &b) {
    return std::abs(a.x - b.x) < noise_mm && std::abs(a.y - b.y) < noise_mm;
}

inline bool none(const Shift &s) {
    return same(s, { 0.f, 0.f });
}

/// Vu deux fois, et pareil
inline bool confirmed(const std::optional<Shift> &first, const std::optional<Shift> &second) {
    return first && second && !none(*first) && same(*first, *second);
}

/// Bilan de l'impression, pour OD3D_PLAN.CSV
struct Report {
    uint16_t checks = 0; ///< arrêts faits
    uint16_t failed = 0; ///< sans mesure sûre : position laissée
    uint16_t fixed = 0; ///< décalages corrigés
    float largest_mm = 0.f; ///< plus grand décalage corrigé, en X ou en Y
};

// ---- Fil de Marlin (origin_check_od3d.cpp) ----

const Report &report();
void on_print_start();
/// G0 à G3 de l'impression, positions natives, comme wiper::on_print_move
void on_print_move(float x0, float y0, float e0, float x1, float y1, float z1, float e1);
/// M2032
void run();

} // namespace od3d::origin_check
