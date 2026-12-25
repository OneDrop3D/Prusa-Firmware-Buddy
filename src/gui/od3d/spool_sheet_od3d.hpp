/// @file
/// OneDrop3D (F1, interface G) : fiche d'une bobine (SPEC_G.md §3.3), ouverte en touchant ou en cliquant une bobine de
/// l'accueil ou de l'étagère. Une feuille haute dessinée par sa page (page_spool_sheet_od3d.hpp, T106) ; au-dessus,
/// l'écran reste tel quel. « Fermer », un toucher au-dessus, le balayage de côté, l'appui long, ou la fiche tirée vers le
/// bas par sa poignée au-delà du tiers de sa hauteur la ferment.
#pragma once

#include "canvas_od3d.hpp"

#include <cstdint>

namespace od3d {

/// Ouvre la fiche de l'emplacement index (0 à 4), attend qu'elle se ferme, puis lance l'action choisie. under,
/// under_model : la page de l'écran migré dessous (ses coins arrondis la laissent voir) ; nullptr : le fond illustré
void open_sheet(uint8_t index, ui::Paint under = nullptr, const void *under_model = nullptr);

/// Cet emplacement peut être chargé ou déchargé : le MMU répond ; sans MMU activé, la seule bobine (INDX : chaque tête). Le
/// bouton principal de la fiche et « Décharger » de l'étagère
bool spool_reachable(uint8_t index);

} // namespace od3d
