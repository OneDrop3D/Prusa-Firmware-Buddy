/// @file
/// OneDrop3D (30/12) : essuyeurs publiés par la communauté, à leur place : partie pure (tests/unit/feature/od3d/wiper_test.cpp).
/// Les cotes sont celles du G-code que chaque auteur donne avec sa pièce (Printables), pas des mesures faites ici. La hauteur
/// n'est donc jamais reprise : elle se montre une fois, pointe au contact (screen_wiper_guide_od3d.hpp).
#pragma once

#include "wiper_math_od3d.hpp"

#include <span>

namespace od3d::wiper {

struct Preset {
    const char *name; ///< le nom de la pièce et son auteur : pas traduit
    Mount mount;
    Rect place; ///< où la buse frotte ; known faux : seulement sa taille, depuis 0
    bool known = true;
};

/// Tampon en silicone de la Bambu Lab A1 : 37 × 8 mm, picots à 1,675 mm des bords (wiper-pathgen, 6d6178)
inline constexpr float a1_length = 37.f - 2 * 1.675f, a1_width = 8.f - 2 * 1.675f;

/// Les plus connus vont dans la liste principale, les autres à part
inline constexpr Preset core_one_known[] = {
    { "Wiper V2 (6d6178)", Mount::bed, { 0, 0, a1_length, a1_width }, false }, // 1499858 : bras à gauche ou à droite, place à montrer
    { "Wiper Remix (Ed)", Mount::bed, { 40, -18, 76, -14 } }, // 1262695, et 1284704 (V1 de 6d6178) : même G-code
    { "Gantry Wiper (TheDarkHood)", Mount::frame, { 188 - a1_length, -12 - a1_width, 188, -12 } }, // 1659836 : picot arrière droit en X188 Y-12
};
inline constexpr Preset core_one_more[] = {
    { "Wiper corrected (p2xxx)", Mount::bed, { 168, -18, 210, -14 } }, // 1483306, et le kit Blurolls : même trajet
    { "K2 Plus silicone (MarkG)", Mount::bed, { 165, -17.5f, 210, -12.5f } }, // 1314943
};
inline constexpr Preset core_one_l_known[] = {
    { "C1L Wiper (bkerler)", Mount::bed, { 2, -7, 30, -5 } }, // 1483284
};

/// Essuyeur réglé sur p ; sa hauteur (plateau) reste à montrer, et sa place si l'auteur ne la donne pas
constexpr Saved with_preset(Saved s, const Preset &p) {
    s = with_preset(s, Kind::silicone);
    s.mount = p.mount;
    s.rows = 0;
    s.z = 0;
    s.known = p.known ? Saved::corner_a | Saved::corner_b : 0;
    s.ax = to_saved(p.place.x0);
    s.ay = to_saved(p.place.y0);
    s.bx = to_saved(p.place.x1);
    s.by = to_saved(p.place.y1);
    return s;
}

/// Encore à la place de p (ou, sans place donnée, de sa taille) : son nom se montre
constexpr bool matches(const Saved &s, const Preset &p) {
    const Saved q = with_preset(s, p);
    if (s.kind != q.kind || s.mount != q.mount) {
        return false;
    }
    if (!p.known) {
        const auto near = [](int a, int b) { return a - b <= 2 && b - a <= 2; };
        return near(s.bx - s.ax, q.bx) && near(s.by - s.ay, q.by);
    }
    return s.ax == q.ax && s.ay == q.ay && s.bx == q.bx && s.by == q.by;
}

/// Préréglage choisi, sa place pas encore montrée : seulement le coin arrière droit, le reste vient de la taille du tampon
constexpr bool only_size(const Saved &s) {
    return s.kind == Kind::silicone && !s.known && s.bx > 0 && s.by > 0 && !s.ax && !s.ay;
}

} // namespace od3d::wiper
