/// @file
/// OneDrop3D (F43) : emplacement chargé jusqu'à la buse retenu après un redémarrage ou un flash.
///
/// - Mémoire : config_store « OD3D Loaded Filament » (emplacement, matière, date), tenue à jour par step() d'après
///   l'état de Prusa (MMU2::get_current_tool) quand il est sûr (certain_slot : aucun changement d'outil interrompu) :
///   effacée dès qu'une commande du MMU commence (chargement, déchargement, changement d'outil, éjection, coupe) ou que
///   l'emplacement n'est plus sûr, réécrite quand l'imprimante est au repos, ou une minute après pendant une impression
///   (coupure de courant). La matière est celle du
///   chargement : changer ensuite celle de l'emplacement chargé ne la réécrit pas.
/// - Démarrage du MMU : si FINDA et le capteur de l'extrudeur voient du filament, que le MMU ne contredit pas
///   l'emplacement et que sa matière n'a pas changé, Prusa le reprend comme après un changement d'outil réussi
///   (MMU2::RestoreLoadedTool). Sinon, comportement de Prusa et mémoire effacée.
/// - « Chargé » (étagère, accueil, fiche de bobine), PA, « Charger » : loaded_slot(), jamais l'outil 0 que Prusa rend
///   quand le MMU ne répond pas, ni un emplacement dont un changement d'outil a été interrompu.
#pragma once

#include "filament_memory_math_od3d.hpp"

#include <cstdint>
#include <optional>

namespace od3d::filament_memory {

/// Emplacement dans la buse (nozzle_slot() de filament_memory_math_od3d.hpp) : celui de Prusa, seulement s'il est sûr
/// et si FINDA et le capteur de l'extrudeur voient du filament ; aucun si le MMU activé ne répond pas ; sans MMU,
/// l'outil unique sauf si la tête voit qu'il n'y a rien. Lisible de toute tâche
std::optional<uint8_t> loaded_slot();

/// M2030 : rien dans l'extrudeur, sûr (surely_empty). Lisible de toute tâche
bool extruder_empty();

/// Emplacement du filament à sortir de la buse, sa matière connue (unload_slot) ; nullopt : à demander à l'utilisateur.
/// Lisible de toute tâche
std::optional<uint8_t> slot_to_unload();

/// M702 : l'outil dont la matière donne la température. Le MMU sort ce qui est dans la buse, quel que soit l'outil demandé
/// (sans T, Prusa prend l'outil 1). nullopt : un filament est là, sa matière n'est pas connue : M702 la demande. Un
/// déchargement que personne n'a demandé ne se met donc en file que si slot_to_unload() répond
std::optional<uint8_t> unload_tool(uint8_t asked);

/// Emplacement où imprimer le T0 d'un G-code mono-outil de matière file_material (single_tool_choice), MMU actif ;
/// l'emplacement 1 sinon. « Avant l'impression » le montre, « Imprimer maintenant » y associe le T0
/// (marlin_print_preview). Lisible de toute tâche
uint8_t single_tool_slot(const char *file_material);

/// Boucle de Marlin (marlin_server, idle) : décision au démarrage du MMU, puis mémoire tenue à jour
void step();

// ---- Filament gardé dans la buse d'une impression à l'autre (retour du 24/11) ----
// Prusa le déchargeait à la fin et à l'arrêt, parce que le G-code de départ de PrusaSlicer pour la CORE One MMU3 compte
// que T<n> n'amène le filament qu'aux roues de l'extrudeur : il pousse ensuite jusqu'à la buse (« load to the nozzle »)
// à 15 mm au-dessus du plateau, puis la ligne de purge amorce. Le premier T d'une impression reprend donc le filament
// gardé : le même est reculé de start_load_mm, que ce mouvement remet (il revient au bout de la buse, rien ne sort en
// l'air), un autre est d'abord déchargé avec sa pointe façonnée (ramming), comme Prusa hors impression.

/// parking_pos_retraction 84 + extra_loading_move −52 − 15 du profil PrusaSlicer de la CORE One MMU3. Un autre profil pousse
/// une autre longueur : c'est toujours ce recul qui est remis (StartPurge)
inline constexpr float start_load_mm = 17.f;

/// Départ d'une impression (marlin_server, PrintInit) : le prochain changement d'outil du MMU est celui du G-code de
/// départ, seulement si l'impression part du début du fichier. Reprise à une position du fichier : son G-code de départ
/// ne repasse pas, il n'y a ni « load to the nozzle » à compenser ni pointe à refaire (audit U-07)
void on_print_start(bool from_file_start);

/// Le premier changement d'outil depuis on_print_start() n'est pas passé (il n'est pas pris : take_…). Ne dit rien de
/// l'impression elle-même, qui a pu s'arrêter avant
bool print_start_tool_change_pending();

/// MMU2::tool_change : premier changement d'outil depuis on_print_start(), rendu une seule fois
bool take_print_start_tool_change();
/// Il est fini. Avant, une coupure de courant le garde (save_start) : la reprise le refait
void print_start_tool_change_done();

// ---- Purge du départ raccourcie quand le filament est gardé (retour du 26/11) ----
// La ligne de purge du profil MMU3 de PrusaSlicer, devant le plateau (Y −2,5), extrude 51 mm pour chasser le filament
// précédent ; celle de l'imprimante sans MMU, 19 mm. Quand le premier T garde le même filament dans la buse, ses tracés
// n'extrudent que short_purge_mm, comme sans MMU ; le reste du trajet se fait sans extruder. Un autre filament : la
// purge du profil, entière. Longueur : short_purge_mm (filament_memory_math_od3d.hpp).

/// MMU2::tool_change : le premier T garde le filament et l'a reculé de start_load_mm, la purge qui suit est raccourcie
void start_short_purge();

/// G0/G1 (fil de Marlin, E relatif) : E à extruder [mm], de hors de cette suite du premier T (StartPurge::extrude)
float start_purge_e(bool xy, bool e_only, float de, float y_to);

/// Un autre T : la purge raccourcie de la bobine gardée ne vaut plus
void forget_start_purge();

// ---- Chauffe du départ (28/12, règles : StartHeat). Fil de Marlin ----

/// Consigne d'impression avant le premier T : M104 S et M109 S du fichier, ou M2030 (trusted). Une autre commande : inchangée
StartHeat::Order start_heat(int16_t target, bool trusted = false);

/// Buse réglée à la main entre-temps. Faux : le départ n'attend rien, à poser comme d'habitude
bool start_heat_by_hand(int16_t celsius);

/// Premier T : la consigne du fichier est posée (le filament d'avant est sorti), puis atteinte (le nouveau est chargé)
void start_heat_release();
void start_heat_wait();

/// G29 P1 … C du fichier, derniers points palpés avant la purge : buse vide et dilatation corrigée, elle monte déjà vers sa
/// température d'impression, comme avec M2030. Vrai : à palper à la température mesurée
bool heat_while_probing();

/// Le premier T du fichier garde le filament qui est dans la buse (ou on ne sait pas ce qu'il fera)
bool start_keeps();

StartState save_start();
void restore_start(const StartState &state);

/// Température où sortir le filament qui est dans la buse : celle de sa matière ; 0 : inconnue
int16_t unload_celsius();

} // namespace od3d::filament_memory
