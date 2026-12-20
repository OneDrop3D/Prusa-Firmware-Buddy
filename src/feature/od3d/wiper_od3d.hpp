/// @file
/// OneDrop3D (T225) : essuyeur de buse : nettoyage toutes les N couches pendant l'impression, essuyeur à la place
/// relevée par l'utilisateur. Règles et calculs : wiper_math_od3d.hpp ; code : M2031 ; menu : gui/od3d/screen_wiper_od3d.hpp.
///
/// Toutes les places sont en coordonnées machine : elles valent avec ou sans le nivellement du plateau.
#pragma once

#include "wiper_math_od3d.hpp"

#include <cstdint>

namespace od3d::wiper {

/// S de M2031
enum class Action : uint8_t {
    clean,
    corner_a, ///< place de la buse : premier coin, du côté où elle arrive
    corner_b,
    height,
    add_row,
    clear_rows,
    release, ///< X et Y libres, la tête se pousse à la main
    measure, ///< mesure où elle a été posée, par la distance jusqu'aux butées
    count,
};

/// Résultat de la dernière action, montré par le menu
enum class Result : uint8_t {
    none,
    done,
    not_placed,
    ceiling,
    print_near,
    not_homed,
    failed,
};

// ---- Interface ou fil de Marlin ----

Saved settings();
void set_settings(const Saved &s);
Result last_result();
/// Change à chaque action finie et à chaque réglage : le menu se redessine
uint8_t revision();

// ---- Fil de Marlin ----

/// from_start : le fichier part de son début ; sinon (reprise après une coupure), la pièce déjà là n'est pas connue
void on_print_start(bool from_start);
/// G0 à G3 de l'impression, positions natives ; bulge : ce qu'un arc peut dépasser de ses deux bouts
void on_print_move(float x0, float y0, float e0, float x1, float y1, float z1, float e1, float bulge = 0.f);
/// M2031 ; periodic : demandé par on_print_move
void run(Action action, bool periodic);

} // namespace od3d::wiper
