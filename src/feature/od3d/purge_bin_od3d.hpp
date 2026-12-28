/// @file
/// OneDrop3D (27/12) : bac de purge posé devant le plateau. Ce qui sort de la buse en l'air y tombe : la purge du départ d'une
/// impression (au lieu de la ligne tracée sur la plaque), le chargement, le déchargement et la fin de l'impression ; puis un
/// coup de brosse. Règles : purge_bin_math_od3d.hpp ; places : mapi::get_parking_position ; menu : gui/od3d/screen_purge_bin_od3d.hpp.
#pragma once

#include "purge_bin_math_od3d.hpp"

#include <option/has_indx.h>
#include <optional>
#include <printers.h>

/// CORE One seulement : la place a été relevée sur son plateau, sa brosse et son bac. L'INDX a son bac à lui
#define OD3D_PURGE_BIN() (PRINTER_IS_PRUSA_COREONE() && !HAS_INDX())

namespace od3d::purge_bin {

struct Spot {
    float x, y;
};

// ---- Tous fils ----

Saved settings();
void set_settings(const Saved &s);
/// Où la buse verse ; rien : pas de bac
std::optional<Spot> spot();

// ---- Fil de Marlin ----

/// from_start : le fichier part de son début ; sinon son G-code de départ ne passe pas
void on_print_start(bool from_start);
void on_print_end();
/// La purge de cette impression sera suivie : M2030 peut aller au bac. Faux après une coupure de courant, qui saute le départ
bool armed();
/// M2030 : tête au-dessus du bac, au lieu de la place de la purge du fichier (x, y, z)
void arrived(float x, float y, float z);
/// G0 et G1, destination lue. \returns vrai : le mouvement est fait, d'une autre façon
bool take_move();
/// G2 et G3 : le filament reculé pendant la brosse est rendu avant de tracer. \returns faux : interrompu, la ligne sera relue
bool give_back();
/// Filament déchargé à la fin d'une impression, ou à son arrêt, avant que la tête quitte le bac
void after_unload();

} // namespace od3d::purge_bin
