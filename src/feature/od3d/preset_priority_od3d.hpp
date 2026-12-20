/// @file
/// OneDrop3D (17/12) : préréglages prioritaires sur le fichier pendant une impression (règles : preset_priority_math_od3d.hpp).
/// Réglages › Filament › un préréglage › « Prioritaire sur le fichier » (buse, plateau, chambre). Crochets : M104, M109 S,
/// M140, M190, M141 et M191 venus du fichier ; jamais une commande de la console ou de Connect, une mesure, un fichier stylo.
#pragma once

#include "preset_priority_math_od3d.hpp"

#include <filament.hpp>
#include <tool_index.hpp>
#include <option/has_chamber_api.h>
#if HAS_CHAMBER_API()
    #include <marlin_stubs/feature/chamber/M141_M191.hpp>
#endif

namespace od3d::preset_priority {

// ---- Tous threads ----

bool enabled(Param p, PresetFilamentType preset);
void set_enabled(Param p, PresetFilamentType preset, bool on);

/// Maximum de la chambre pour un préréglage : le plus bas de celui de Prusa et de celui de l'utilisateur ; 0 : aucun
int16_t chamber_limit(PresetFilamentType preset);

/// Les outils employés d'un fichier et leurs préréglages, pour la buse ou le plateau : la même lecture sert à
/// l'impression (GCodeInfo) et à « Avant l'impression » (print_info::FileInfo)
struct Demands {
    Param param; ///< nozzle ou bed
    int16_t start = 0, start_other = 0; ///< température du G-code de départ (0 : inconnue), et celle de l'outil qu'il chauffe
    uint8_t n = 0;
    std::array<Demand, VirtualToolIndex::count> list {};

    /// spool : l'emplacement de l'outil ; material : sa matière dans le fichier (« PLA »). Un préréglage sert si la bobine
    /// porte aussi son nom (avec une couleur, c'est un filament ad hoc du même nom) ou si elle est inconnue
    void add(VirtualToolIndex spool, std::string_view material, const FileTemps &temps);
    std::span<const Demand> used() const { return { list.data(), n }; }
};

/// Les mêmes, pour la chambre
struct ChamberDemands {
    uint8_t n = 0;
    std::array<ChamberDemand, VirtualToolIndex::count> list {};

    void add(VirtualToolIndex spool, std::string_view material);
    std::span<const ChamberDemand> used() const { return { list.data(), n }; }
    /// La cible que la chambre prendra : chamber_target(), au plus ce qu'elle tient ; 0 : celle du fichier, ou aucune
    /// régulation (ventilateurs à la main)
    int16_t target() const;
};

/// Température d'impression d'un outil du fichier, préréglage prioritaire compris ; 0 : inconnue
int16_t file_nozzle(GcodeToolIndex tool);

/// Pendant l'impression, la consigne celsius vient d'un préréglage (pour la marquer à l'écran)
bool shown(Param p, int celsius);

// ---- Thread de Marlin ----

/// Consigne à poser pour un M104 S ou un M109 S (nozzle), un M140 ou un M190 (bed). trusted : elle vient du fichier sans
/// passer par la file des commandes (préchauffe de l'aperçu, mesure automatique du PA au départ)
int16_t nozzle_for_print(int16_t requested, bool trusted = false);
int16_t bed_for_print(int16_t requested, bool trusted = false);

#if HAS_CHAMBER_API()
/// M141 et M191 : la cible du préréglage à la place de celle du fichier ; choisie à la main pendant l'impression, elle reste
PrusaGcodeSuite::M141Args chamber_for_print(PrusaGcodeSuite::M141Args args);

/// Cible des aérations : celle de la chambre si toutes les matières ont une cible prioritaire, sinon celle de Prusa (la
/// matière la plus exigeante), comme après un choix à la main
std::optional<uint8_t> vents_target(std::optional<uint8_t> prusa);

void chamber_by_hand(); ///< la cible vient d'être choisie à la main : elle reste jusqu'à la fin de l'impression
bool chamber_is_by_hand();
#endif

/// Départ d'une impression : pose la cible de la chambre ; from_usb : le fichier de GCodeInfo, pas le port série
void on_print_start(bool from_usb);

/// Reprise après une coupure de courant, tête garée : vrai tant que les métadonnées du fichier, relues par l'écran
/// d'impression, manquent à un préréglage prioritaire ou au plateau froid. Sans elles, le prochain changement d'outil remettrait la température
/// du fichier en cours de pièce. 20 s au plus, jamais si le fichier ne se lit pas
bool awaits_file();

} // namespace od3d::preset_priority
