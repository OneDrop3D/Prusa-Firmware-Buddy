/// @file
/// OneDrop3D (17/12) : préréglages prioritaires sur le fichier pendant une impression (règles : preset_priority_math_od3d.hpp).
/// Réglages › Filament › un préréglage › « Prioritaire sur le fichier » (buse, plateau, chambre). Crochets : M104, M109 S,
/// M140, M190, M141 et M191 venus du fichier ; jamais une commande de la console ou de Connect, une mesure, un fichier stylo.
#pragma once

#include "preset_priority_math_od3d.hpp"

#include <filament.hpp>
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

/// Valeurs prioritaires de la matière d'un outil du fichier ; 0 : le fichier garde la main
struct Wish {
    int16_t nozzle = 0, bed = 0;
    ChamberDemand chamber {};
};
/// spool : la bobine de l'outil ; material : sa matière dans le fichier (« PLA »). Un préréglage sert si les deux portent
/// son nom (une bobine avec une couleur est un filament ad hoc du même nom) ou si la bobine est inconnue
Wish wish(const FilamentType &spool, std::string_view material);

/// Pendant l'impression, la consigne celsius vient d'un préréglage (pour la marquer à l'écran)
bool shown(Param p, int celsius);

// ---- Thread de Marlin ----

/// Consigne à poser pour un M104 S ou un M109 S (nozzle), un M140 ou un M190 (bed). trusted : elle vient du fichier sans
/// passer par la file des commandes (préchauffe de l'aperçu)
int16_t nozzle_for_print(int16_t requested);
int16_t bed_for_print(int16_t requested, bool trusted = false);

#if HAS_CHAMBER_API()
/// M141 et M191 : la cible du préréglage à la place de celle du fichier ; choisie à la main pendant l'impression, elle reste
PrusaGcodeSuite::M141Args chamber_for_print(PrusaGcodeSuite::M141Args args);

/// Cible des aérations : celle de la chambre quand un préréglage la donne, sinon celle de Prusa
std::optional<uint8_t> vents_target(std::optional<uint8_t> prusa);

void chamber_by_hand(); ///< la cible vient d'être choisie à la main : elle reste jusqu'à la fin de l'impression
#endif

/// Départ d'une impression : pose la cible de la chambre ; from_usb : le fichier de GCodeInfo, pas le port série
void on_print_start(bool from_usb);

} // namespace od3d::preset_priority
