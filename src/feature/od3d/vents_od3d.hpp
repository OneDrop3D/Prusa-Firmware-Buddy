/// @file
/// OneDrop3D (30/12) : place du levier des aérations du haut, quand ce n'est pas celui de Prusa. La tête le pousse le long de X,
/// de « from » à « to », sur la ligne y (automatic_chamber_vents.cpp). Partie pure : tests/unit/feature/od3d/config_clone_test.cpp.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace od3d::vents {

/// Gardé tel quel (od3d_store) [mm]
struct Place {
    int16_t custom = 0; ///< 0 : la place de Prusa
    int16_t y = 0;
    int16_t open_from = 0, open_to = 0;
    int16_t close_from = 0, close_to = 0;

    constexpr bool operator==(const Place &) const = default;
};
static_assert(sizeof(Place) == 12);

inline constexpr int16_t min_push_mm = 5, max_push_mm = 60;

struct Limits {
    int16_t x_min, x_max;
    int16_t y_min; ///< la course de la tête
    int16_t y_safe; ///< d'où elle part, et où elle revient : devant elle, rien ne gêne
};

/// Tout reste dans la course, et chaque geste pousse vraiment
constexpr bool valid(const Place &p, const Limits &l) {
    const auto push = [&](int16_t from, int16_t to) {
        const int d = from > to ? from - to : to - from;
        return std::min(from, to) >= l.x_min && std::max(from, to) <= l.x_max && d >= min_push_mm && d <= max_push_mm;
    };
    return p.y >= l.y_min && p.y < l.y_safe && push(p.open_from, p.open_to) && push(p.close_from, p.close_to);
}

/// Où le levier est lâché : un peu en arrière
constexpr float release(int16_t from, int16_t to) {
    return float(to) + (from > to ? 4.f : -4.f);
}

} // namespace od3d::vents
