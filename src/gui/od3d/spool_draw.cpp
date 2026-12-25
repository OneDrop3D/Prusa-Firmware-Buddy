/// @file
#include "spool_draw.hpp"

#include <algorithm>
#include <cmath>

namespace od3d::spool {

namespace {

    // Couleurs fixes de la bobine (SPEC_G.md §1.12)
    constexpr Color rim_color = Color::from_raw(0x5F636A);
    constexpr Color flange_color = Color::from_raw(0x2E3035);
    constexpr Color flange_edge_color = Color::from_raw(0x55595F);
    constexpr Color empty_color = Color::from_raw(0x17181B);
    constexpr Color hub_edge_color = Color::from_raw(0x44474D);
    constexpr Color hub_color = Color::from_raw(0x26282C);
    constexpr Color hub_ring_color = Color::from_raw(0x7A7E85);
    constexpr Color hole_color = Color::from_raw(0x111215);

    /// p % du rayon r, arrondi au pixel
    constexpr int pct(int p, int r) {
        return (p * r + 50) / 100;
    }

} // namespace

Disc::Disc(const Look &look, uint8_t diameter)
    : radius(std::min<int>(diameter, max_diameter) / 2) {
    const int r = radius;
    const Color filament = look.filament.value_or(empty_color), filament_dark = shade(filament);
    // Bandes de la maquette en % du rayon ; les bords fins gardent au moins 1 px
    const int rim = std::max(0, std::min(pct(96, r), r - 1));
    const int flange = pct(87, r);
    const int flange_edge = std::max(0, std::min(pct(84, r), flange - 1));
    const int hub_edge = hub_d(2 * r) / 2;
    // Bord de l'enroulement : 34 % (vide) à 82 % (pleine) du rayon
    const int edge_pct = look.filament ? 34 + (48 * std::max<int>(8, std::min<int>(100, look.fill_percent)) + 50) / 100 : 34;
    const int winding = std::max<int>(hub_edge, std::min<int>(pct(edge_pct, r), flange_edge));
    const int hub = std::max(0, std::min(pct(30, r), hub_edge - 1));
    const int hub_ring = pct(19, r);
    const int hole = std::max(0, std::min(pct(15, r), hub_ring - 1));
    for (int rho = -1; rho < r; ++rho) {
        bands[rho + 1] = rho >= rim ? rim_color
            : rho >= flange         ? flange_color
            : rho >= flange_edge    ? flange_edge_color
            : rho >= winding        ? empty_color
            // Anneaux depuis le bord : 2 px de la couleur, 1 px sombre ; sous Ø20 ils tomberaient sous le pixel
            : rho >= hub_edge ? (r >= 10 && (winding - 1 - rho) % 3 == 2 ? filament_dark : filament)
            : rho >= hub      ? hub_edge_color
            : rho >= hub_ring ? hub_color
            : rho >= hole     ? hub_ring_color
                              : hole_color;
    }
}

Color Disc::pixel(int x, int y, Color back) const {
    if (x < 0 || y < 0 || x >= 2 * radius || y >= 2 * radius) {
        return back;
    }
    return at_radius(radius_in_square(x, y, 2 * radius), back);
}

Color shade(Color c) {
    const auto dim = [](uint8_t v) { return static_cast<uint8_t>((v * 72 + 50) / 100); };
    return Color::from_rgb(dim(c.r), dim(c.g), dim(c.b));
}

Color default_color(std::string_view material) {
    struct Entry {
        std::string_view name;
        Color color;
    };
    // Couleurs de filament de la maquette, une par matière courante
    static constexpr Entry table[] = {
        { "PLA", tint::orange },
        { "PETG", tint::blue },
        { "ASA", tint::red },
        { "ABS", tint::white },
        { "PVB", tint::yellow },
        { "FLEX", tint::green },
        { "TPU", tint::green },
        { "PA", tint::black },
        { "PC", tint::violet },
    };
    for (const Entry &e : table) {
        if (material == e.name) {
            return e.color;
        }
    }
    return tint::grey;
}

} // namespace od3d::spool
