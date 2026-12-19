/// @file
/// OneDrop3D (19/12, « modifier la température d'impression des 2 filaments et celle du ramming ») : à quelle bobine et à
/// quelle étape s'adresse chaque consigne de buse d'un fichier à plusieurs bobines, et la valeur choisie à la main qui la
/// remplace. À chaque changement, PrusaSlicer écrit M104 du ramming (20 °C sous l'impression), M104 de la bobine suivante,
/// puis T. Partie pure (tests/unit/feature/od3d/hand_temps_test.cpp, extraits d'un vrai fichier).
#pragma once

#include "preset_priority_math_od3d.hpp"

namespace od3d::hand_temps {

using preset_priority::Demand;

inline constexpr uint8_t max_tools = 5;
inline constexpr uint8_t no_tool = 0xff;

/// Valeur la plus basse à choisir, 10 °C au-dessus d'EXTRUDE_MINTEMP : plus bas, la buse peut passer dessous pendant le ramming
/// ou la purge, et Marlin n'extruderait plus
inline constexpr int16_t min_celsius = 180;

enum Kind : uint8_t {
    print,
    ramming,
    kind_count,
};

/// Choisies à la main, par outil du fichier ; 0 : celle du fichier
using Temps = std::array<std::array<int16_t, max_tools>, kind_count>;

/// Suit les consignes du fichier d'un T à l'autre
struct Follower {
    uint8_t tool = no_tool; ///< outil du fichier dont la bobine est dans la buse (avant le premier T : celui du départ)
    bool changing = false; ///< du ramming au T : la buse n'est plus à la température d'impression de tool
    int16_t file = 0; ///< dernière consigne du fichier, préréglages compris ; 0 : la chauffe d'impression n'a pas commencé
    std::array<int16_t, max_tools> rammed {}; ///< ramming vu dans le fichier ; 0 : pas encore

    constexpr void on_tool(uint8_t t) {
        tool = t;
        changing = false;
    }

    /// Consigne à poser pour un M104 S ou un M109 S du fichier. base : la même, préréglages compris ; printing : la pièce a
    /// commencé (avant, une température basse est celle du palpage)
    constexpr int16_t on_order(int16_t requested, int16_t base, bool printing, std::span<const Demand> used, const Temps &hand) {
        const auto asks = [requested](const Demand &d) { return d.other > 0 && (requested == d.other || requested == d.first); };
        const Demand *own = nullptr, *next = nullptr;
        for (const Demand &d : used) {
            if (d.tool == tool) {
                own = &d;
            } else if (!next && asks(d)) {
                next = &d; // à températures égales, la première : on_tool() et current() corrigent au T
            }
        }
        const bool own_print = own && asks(*own) && !(changing && next);
        if (!printing && (!own_print || requested < min_celsius)) {
            return base; // palpage ; un .bgcode peut donner ses 170 °C comme première couche
        }
        file = base;
        if (own_print) {
            changing = false;
            return pick(hand[print][tool], base);
        }
        // shortcut: un M104 plus bas ajouté à la main dans le trancheur passe pour un ramming jusqu'au T ; à distinguer par le
        // M591 S0 qui suit si un fichier réel le demande
        if (own && !changing && requested < own->other) {
            changing = true;
            rammed[tool] = requested;
            return pick(hand[ramming][tool], base);
        }
        if (own && next) {
            changing = true;
            return pick(hand[print][next->tool], base);
        }
        return base;
    }

    /// Consigne d'impression de la bobine en place ; 0 : pas encore connue
    constexpr int16_t current(const Temps &hand) const {
        return file > 0 && tool < max_tools ? pick(hand[print][tool], file) : 0;
    }

private:
    static constexpr int16_t pick(int16_t by_hand, int16_t base) { return by_hand > 0 ? by_hand : base; }
};

/// Gardé par la coupure de courant (power_panic_storage.hpp)
struct State {
    Follower follower;
    Temps hand {};
};

} // namespace od3d::hand_temps
