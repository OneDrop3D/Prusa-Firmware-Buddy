/// @file
/// OneDrop3D (F44) : maillage du plateau gardé et repris, côté firmware (fil de Marlin). Principe, conditions et
/// contrôle : mesh_memory_math_od3d.hpp. Branché dans le G29 P1 de Prusa (ubl_G29.cpp) :
/// - G29 P1 sans C : restore() remet les points gardés dans le maillage et rend les 4 points de contrôle, laissés vides ;
///   G29 les palpe comme ses autres points (probe_major_points), puis verify() corrige le maillage de leur écart moyen,
///   ou l'efface : palpage complet, comme Prusa ;
/// - après le palpage, on_probed() garde le maillage d'une impression (G29 P1 sans zone : zone M555 du fichier) et son
///   extension près de la purge (G29 P1 … C). Un palpage à zone donnée (mesures OneDrop3D, G-code tapé) peut reprendre
///   le maillage gardé mais ne le remplace pas.
/// Le maillage d'une impression est toujours gardé. « Avant l'impression » propose « Maillage : repris / nouveau » dès
/// qu'il peut servir (PrintChoice) ; par défaut le réglage « Réutiliser le maillage par défaut » (désactivé : nouveau).
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include <feature/print_area.h>
#include <option/has_mmu2.h>
#include <printers.h>

/// Le maillage gardé (Record de mesh_memory_math_od3d.hpp : grille 7 × 7, éléments du config_store) n'existe que sur la
/// CORE One. Ailleurs (CORE One L : grille 9 × 9 ; INDX : config_store plein) rien n'est gardé ni repris, l'interface
/// n'en parle pas.
/// shortcut: CORE One seulement ; pour la CORE One L, un Record à la taille de sa grille, dans un nouvel élément.
#define OD3D_MESH_MEMORY() (HAS_MMU2() && PRINTER_IS_PRUSA_COREONE())

namespace od3d::mesh_memory {

/// Choix du réglage « Réutiliser le maillage » : âge maximal [h] ; 0 = désactivé (par défaut)
inline constexpr std::array<uint8_t, 4> age_choices { 0, 6, 24, 72 };

uint8_t max_age_hours();
void set_max_age_hours(uint8_t hours);

/// « Refaire le maillage » : oublie le maillage gardé, la prochaine impression palpe tout
void forget();

/// Un maillage est gardé
bool has_mesh();

/// « Avant l'impression » : le maillage gardé peut servir si on le reprend (pas trop vieux, même buse, plaque et sonde),
/// quel que soit le réglage ; les températures et la zone ne se vérifient qu'au G29
bool offered();

/// « Avant l'impression », juste avant marlin_client::print_start : reprise, ou palpage complet pour cette impression
void choose_for_next_print(bool reuse);

/// marlin_server, à chaque demande d'impression : elle prend le choix posé juste avant, sinon le réglage
void on_print_request();

// ---- Pour G29 P1 (fil de Marlin) ----

/// G29 P1 sans C : si le maillage gardé peut servir pour probe_area, le remet dans le maillage (le reste vide) et rend
/// le masque des points de contrôle, laissés vides pour que G29 les palpe ; 0 : rien de repris, maillage inchangé
uint64_t restore(const PrintArea::rect_t &probe_area);

/// Après le palpage des points de contrôle : true, maillage corrigé de leur écart moyen ; false, maillage effacé (à
/// palper en entier)
bool verify(uint64_t checks);

/// Après G29 P1 réussi ou non. extend : G29 P1 … C ; print_area : zone de l'impression (M555), pas de zone donnée ;
/// reused : maillage repris par restore() et verify()
/// S3 : y cherche aussi un point bien plus haut que les autres (find_bump), seulement dans le maillage d'une impression
/// (ni le stylo, ni les mesures à zone donnée comme le PA)
void on_probed(bool extend, bool print_area, bool reused);

// ---- S3 : point bien plus haut que les autres (saleté sur ou sous la tôle) : on prévient, l'impression continue ----

struct BumpAt {
    int16_t x_mm, y_mm;
};

/// Tout fil : le point signalé pour l'impression en cours ; nullopt : aucun
std::optional<BumpAt> bump();

/// Interface : le même, une seule fois
std::optional<BumpAt> take_bump();

/// Fil de Marlin, pour OD3D_PLAN.CSV (régler les seuils sur de vraies mesures) : la plus grande hauteur trouvée dans les
/// maillages palpés pour cette impression, signalée ou non
struct Highest {
    int16_t um = 0; ///< 0 : rien ne dépasse, ou pas palpé (maillage repris)
    bool kept = false; ///< comparé au maillage gardé, sinon aux voisins seuls
};
Highest highest_point();

} // namespace od3d::mesh_memory
