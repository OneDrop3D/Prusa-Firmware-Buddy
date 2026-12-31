/// @file
/// OneDrop3D (31/12) : la paroi visible évite les vitesses qui font vibrer la machine (VFA, fines lignes verticales).
///
/// « Vitesses critiques » (speed_map_od3d.hpp, M1993) les mesure à l'accéléromètre ; à la fin, choose() garde pour chacune
/// une vitesse plus calme, juste en dessous. Pendant l'impression, le planificateur trace la paroi visible
/// (feature_marks_od3d.hpp) à cette vitesse quand le fichier en demande une mauvaise : jamais plus vite que le fichier, 15 mm/s
/// de moins au plus par vitesse évitée. 
/// shortcut: vitesse le long du trajet, mesurée en X et en Y seulement : une paroi en diagonale (un moteur plus rapide que
/// l'autre) n'est pas mieux évitée ; à revoir avec une mesure en diagonale. Sans dépendance : testé dans tests/unit/feature/od3d/speed_map_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace od3d::wall_speed {

/// Vitesse à éviter et celle qui la remplace [mm/s] ; speed 0 : place vide
struct Pair {
    uint8_t speed;
    uint8_t target;
    bool operator==(const Pair &) const = default;
};
using List = std::array<Pair, 10>; ///< cinq par axe au plus (speed_map::max_critical)

inline constexpr float band = 5.f; ///< de part et d'autre d'une vitesse à éviter [mm/s] : le pas de la mesure

/// Vitesse à prendre au lieu de v
constexpr float avoid(const List &list, float v) {
    for (size_t pass = 0; pass < list.size(); ++pass) { // une vitesse de remplacement peut toucher une autre bande
        float next = v;
        for (const Pair &p : list) {
            if (p.speed > 0 && v > float(p.speed) - band && v < float(p.speed) + band) {
                next = std::min(next, float(p.target));
            }
        }
        if (next >= v) {
            break;
        }
        v = next;
    }
    return v;
}

/// Paires d'après la mesure : x, y : énergie de chaque vitesse start + i × step ; critical_x, critical_y : indices à éviter.
/// Remplaçante : la plus proche, d'une à trois mesures plus bas, nettement plus calme sur les axes où ça vibre ; sinon la plus
/// calme des trois
inline List choose(std::span<const float> x, std::span<const float> y, std::span<const uint8_t> critical_x, std::span<const uint8_t> critical_y, float start, float step) {
    List list {};
    size_t n = 0;
    const auto has = [](std::span<const uint8_t> l, size_t i) { return std::ranges::find(l, uint8_t(i)) != l.end(); };
    const auto at = [](std::span<const float> v, size_t i) { return i < v.size() && std::isfinite(v[i]) ? v[i] : INFINITY; };
    for (size_t c = 1; c < std::max(x.size(), y.size()) && n < list.size(); ++c) {
        const bool in_x = has(critical_x, c), in_y = has(critical_y, c);
        if (!in_x && !in_y) {
            continue;
        }
        // 1 : aussi fort que la vitesse à éviter
        const auto level = [&](size_t i) { return std::max(in_x ? at(x, i) / at(x, c) : 0.f, in_y ? at(y, i) / at(y, c) : 0.f); };
        size_t best = c - 1;
        for (size_t back = 1; back <= 3 && back <= c; ++back) {
            const size_t i = c - back;
            if (has(critical_x, i) || has(critical_y, i)) {
                continue;
            }
            if (level(i) < level(best) || has(critical_x, best) || has(critical_y, best)) {
                best = i;
            }
            if (level(i) < 0.75f) {
                break;
            }
        }
        list[n++] = { uint8_t(std::lround(start + float(c) * step)), uint8_t(std::lround(start + float(best) * step)) };
    }
    return list;
}

/// Réglage (Réglages › Impression), lu aussi par la lecture du fichier (feature_marks::wanted)
inline std::atomic<bool> enabled = false;
/// Fil de Marlin (fin de la mesure, planificateur) et démarrage
inline List list {};

inline bool active() {
    return enabled.load(std::memory_order_relaxed) && list[0].speed > 0;
}

} // namespace od3d::wall_speed
