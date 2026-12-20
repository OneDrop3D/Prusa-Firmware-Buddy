/// @file
/// OneDrop3D (F3) : relais de bobine permanents, réglés dans « Fonctions OneDrop3D ».
#pragma once

#include "spool_assign_math_od3d.hpp"
#include "spool_join_math_od3d.hpp"

#include <array>
#include <tool_index.hpp>

namespace od3d {

/// Au départ d'une impression, ajoute les relais « emplacement n vide → emplacement k » des réglages :
/// seulement si la chaîne de n part d'un emplacement que l'impression utilise (Prusa l'exige), si k n'est
/// pas utilisé par l'impression, et sans remplacer un relais déjà choisi pour cette impression.
///
/// Puis le relais automatique (retour de l'utilisateur, 21/11) : chaque emplacement de l'impression sans relais est
/// relayé par un emplacement libre de la même matière et de la même famille de couleur (spool_assign::same_spool), les
/// deux couleurs étant connues (une matière choisie sans couleur ne relaie rien : un PLA rouge ne doit pas devenir bleu).
/// Les relais forment une chaîne si plusieurs emplacements conviennent (1 → 3 → 4). Une bobine finie (reste à 0 g) ne
/// relaie personne.
///
/// Fil de Marlin, les métadonnées du fichier lues (GCodeInfo) : seuls les outils que le fichier emploie occupent un
/// emplacement.
void apply_persistent_spool_joins();

/// Écran d'association (fil de l'interface) : emplacement détaché à la main, ou relais d'un emplacement remplacé. Le départ
/// de cette impression (et « Réimprimer », qui garde l'association) ne les remet pas (MMU-6)
void decline_join(VirtualToolIndex slot);
void decline_joins_of(VirtualToolIndex slot);

/// SpoolJoin::reset() (nouvelle association, autre impression) : tous les relais de nouveau permis
void forget_declined_joins();

/// Fil de Marlin, juste après l'échange des outils des emplacements a et b (spool_remap) : les relais choisis à la main ou
/// par Connect suivent leur outil, ceux des réglages sont refaits
void move_spool_joins(uint8_t a, uint8_t b);

/// « Avant l'impression » : reste de chaque emplacement et des relais que le départ lui donnera [g], -1 si l'un est
/// inconnu. order : emplacement de chaque outil ; used_tools, bit g : le fichier emploie l'outil g. Toute tâche
std::array<int32_t, spool_join_math::slots> left_with_joins(const spool_assign::Order &order, uint8_t used_tools);

/// Fil de Marlin, fin de bobine vue par le capteur (M600 A, SpoolJoin::do_join), avant le verrou des relais : son reste
/// passe à 0, relais ou pas, sauf si le capteur revoit le filament
void on_spool_runout(VirtualToolIndex slot);

} // namespace od3d
