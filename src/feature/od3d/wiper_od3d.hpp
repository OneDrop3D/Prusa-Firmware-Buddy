/// @file
/// OneDrop3D (T226) : essuyeur de buse : nettoyage toutes les N couches pendant l'impression, essuyeur à la place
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
    locate, ///< relève la place de la buse, pour l'assistant : place()
    count,
};

/// Résultat d'une action, dit par le menu
enum class Result : uint8_t {
    none,
    done,
    not_placed,
    ceiling,
    print_near,
    not_homed,
    failed,
};

/// Place de la buse, en coordonnées machine
struct Place {
    float x = 0, y = 0, z = 0;
};

// ---- Interface ou fil de Marlin ----

Saved settings();
void set_settings(const Saved &s);
/// La brosse de Prusa vient d'être cochée ou décochée (Modèle, Matériel) : elle devient l'essuyeur s'il n'y en a pas d'autre
void brush_changed();
Result last_result(); ///< de la dernière action, quelle qu'elle soit
Result last_cleaning(); ///< du dernier nettoyage (audit du 22/12, n° 11 : garder un coin s'écrivait « Dernier nettoyage : Fait »)
/// Change à chaque action finie et à chaque réglage : le menu se redessine
uint8_t revision();
uint8_t run_count(); ///< actions finies
Place place(); ///< de la dernière action locate
BrushShift brush_shift();
void set_brush_shift(BrushShift shift);

// ---- Fil de Marlin ----

/// from_start : le fichier part de son début ; sinon (reprise après une coupure), la pièce déjà là n'est pas connue
void on_print_start(bool from_start);
/// G0 à G3 de l'impression, positions natives ; bulge : ce qu'un arc peut dépasser de ses deux bouts
void on_print_move(float x0, float y0, float e0, float x1, float y1, float z1, float e1, float bulge = 0.f);
/// M2031 ; periodic : demandé par on_print_move
void run(Action action, bool periodic);
/// Purge versée dans le bac (purge_bin_od3d.hpp), un fil pend peut-être de la buse, filament déjà reculé : la nettoie sans la
/// poser. start : départ de l'impression, rien n'est encore sur la plaque
void clean_after_purge(bool start);
/// Arrêt du mode Soigné : la buse se nettoie aussi, si le nettoyage pendant l'impression est réglé et ne vient pas d'être fait
bool wanted_with_origin_check();

} // namespace od3d::wiper
