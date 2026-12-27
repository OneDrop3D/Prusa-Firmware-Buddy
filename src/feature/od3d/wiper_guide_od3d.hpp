/// @file
/// OneDrop3D (27/12, « premier point, deuxième point, troisième point, quatrième point […] et ensuite la hauteur ») : montrer à
/// l'imprimante où est l'essuyeur, partie pure (tests/unit/feature/od3d/wiper_guide_test.cpp). Écran : screen_wiper_guide_od3d.hpp.
#pragma once

#include "wiper_math_od3d.hpp"

#include <array>
#include <optional>

namespace od3d::wiper_guide {

using wiper::Point;
using wiper::Rect;

enum class Step : uint8_t {
    intro, ///< ce qu'on va faire ; l'origine, puis la tête vient devant
    corner1, ///< avant gauche ; puis dans l'ordre du tour : avant droit, arrière droit, arrière gauche
    corner2,
    corner3,
    corner4,
    top, ///< la pointe touche juste le dessus
    depth, ///< jusqu'où elle frotte
    test,
};

constexpr bool is_corner(Step s) {
    return s >= Step::corner1 && s <= Step::corner4;
}
/// Coin de l'étape, 0 à 3
constexpr uint8_t corner_of(Step s) {
    return uint8_t(s) - uint8_t(Step::corner1);
}
/// height : la hauteur se relève (essuyeur du plateau, sauf la brosse de Prusa : l'imprimante la palpe)
constexpr Step next(Step s, bool height) {
    return s == Step::corner4 && !height ? Step::test : s == Step::test ? s : Step(uint8_t(s) + 1);
}
constexpr Step previous(Step s) {
    return s <= Step::corner1 ? Step::intro : Step(uint8_t(s) - 1);
}

using Corners = std::array<Point, 4>;

/// Le 4e coin, déduit des trois premiers : la tête y va seule
constexpr Point fourth(const Corners &c) {
    return { c[0].x + c[2].x - c[1].x, c[0].y + c[2].y - c[1].y };
}

/// Deux points d'un même bord, posés à l'œil
inline constexpr float same_side_mm = 3.f;

/// Le rectangle des quatre coins, chaque bord au milieu de ses deux points ; rien : coins de travers, ou dans un autre ordre
constexpr std::optional<Rect> rectangle(const Corners &c) {
    const auto apart = [](float a, float b) { return a > b ? a - b : b - a; };
    if (apart(c[0].x, c[3].x) > same_side_mm || apart(c[1].x, c[2].x) > same_side_mm || apart(c[0].y, c[1].y) > same_side_mm || apart(c[2].y, c[3].y) > same_side_mm) {
        return std::nullopt;
    }
    const Rect r { (c[0].x + c[3].x) / 2, (c[0].y + c[1].y) / 2, (c[1].x + c[2].x) / 2, (c[2].y + c[3].y) / 2 };
    const float w = r.x1 - r.x0, h = r.y1 - r.y0, length = std::max(w, h);
    if (w < 1 || h < 1 || length < wiper::min_length_mm || length > wiper::max_length_mm) {
        return std::nullopt;
    }
    return r;
}

/// Essuyeur à la place relevée. Arrivée par la gauche et retour à gauche : ce qui se détache tombe du côté profond du bac de purge
constexpr wiper::Saved with_place(wiper::Saved s, const Rect &r, float top, float bottom) {
    s.ax = wiper::to_saved(r.x0);
    s.ay = wiper::to_saved(r.y0);
    s.bx = wiper::to_saved(r.x1);
    s.by = wiper::to_saved(r.y1);
    s.known = wiper::Saved::corner_a | wiper::Saved::corner_b;
    s.rows = 0;
    if (s.mount == wiper::Mount::bed) {
        s.z = wiper::to_saved(top);
        s.depth = uint8_t(std::clamp((top - bottom) * 10.f + 0.5f, 0.f, 255.f));
        s.known |= wiper::Saved::height;
    }
    return s;
}
inline constexpr uint8_t max_depth = 20; ///< [0,1 mm] ; comme la ligne « Profondeur » du menu

/// Brosse de Prusa : ce que ses gestes frottent (nozzle_cleaner_lite, CORE One), et de combien les déplacer pour rester dans
/// la brosse relevée : au milieu en travers ; en long, le moins possible, son plot de palpage suit
struct Used {
    float x0 = 166.5f, y0 = -16.5f, x1 = 196.5f, y1 = -13.5f;
    float min_y = -18.5f; ///< la course de la tête s'arrête à Y -19
};
inline constexpr float max_shift_mm = 5.f;

constexpr std::optional<Point> brush_shift(const Rect &r, const Used &u = {}) {
    if (r.x1 - r.x0 < u.x1 - u.x0) {
        return std::nullopt; // plus courte que ce que la buse frotte : mal relevée
    }
    const Point p { std::clamp(0.f, r.x0 - u.x0, r.x1 - u.x1), std::max((r.y0 + r.y1) / 2 - (u.y0 + u.y1) / 2, u.min_y - u.y0) };
    const bool far = p.x > max_shift_mm || p.x < -max_shift_mm || p.y > max_shift_mm || p.y < -max_shift_mm;
    return far ? std::nullopt : std::optional(p);
}

} // namespace od3d::wiper_guide
