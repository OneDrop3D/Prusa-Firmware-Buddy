/// @file
/// OneDrop3D (17/12) : la bobine de chaque outil du fichier, choisie au départ selon la matière, la couleur et le reste
/// (règle : spool_assign_math_od3d.hpp), pour tous les départs : « Imprimer », PrusaLink, Connect. Une association déjà
/// faite (Connect, « Réimprimer ») est respectée ; un fichier stylo, le MMU coupé, ou Réglages › MMU › répartition des
/// outils sur « Direct » ou « Vide » : rien ne change. Les températures viennent toujours du fichier.
#pragma once

#include "spool_assign_math_od3d.hpp"

namespace od3d::spool_assign {

/// La bobine de l'emplacement, d'après les réglages et le suivi du poids. Lisible de toute tâche
Spool read_spool(uint8_t slot);
Spools read_spools();

/// L'association de maintenant ; tools_mapping::no_tool : outil sans emplacement (association de Connect ou de l'écran
/// de Prusa, outil que le fichier n'emploie pas)
Order current_order();
/// Fil de Marlin : l'association entière, sous un seul verrou (aucune tâche ne la voit à moitié posée)
void set_order(const Order &order);

/// Emplacement de chaque outil du fichier ; single_tool : fichier d'un seul outil, sans T (son outil part de
/// filament_memory::single_tool_slot). Lisible de toute tâche : « Avant l'impression » le montre, apply() le pose.
/// Une association déjà posée n'y change rien : « Imprimer » l'efface (print_start, ResetToolMapping::yes), et les
/// départs qui en gardent une (Connect, « Réimprimer ») ne passent pas par « Avant l'impression »
Order slots_for(const Tools &tools, bool single_tool);

/// Fil de Marlin, dans l'aperçu avant les contrôles de Prusa, les métadonnées lues (GCodeInfo) : pose l'association, puis
/// les relais ; le contrôle du poids de Prusa additionne ainsi toute la chaîne
void apply();

} // namespace od3d::spool_assign
