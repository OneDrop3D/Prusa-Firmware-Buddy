/// @file
/// OneDrop3D (30/12) : réglages de l'imprimante écrits sur la clé USB, et repris par une autre du même modèle (ferme
/// d'impression, imprimante vendue ou remplacée). Règles du fichier : config_clone_math_od3d.hpp.
///
/// Compris : matériel monté (essuyeur et sa place, bac, aérations, MMU, buses, courroies), fonctions, filaments et plaques de
/// l'utilisateur, interface. Jamais : réseau, mots de passe et jetons, statistiques, calibrations (elles sont propres à chaque
/// machine), sécurités coupées (porte, ventilateurs) ni consentements.
#pragma once

#include "config_clone_math_od3d.hpp"

namespace od3d::config_clone {

enum class Result : uint8_t {
    ok,
    no_drive,
    no_file,
    write_failed,
    damaged, ///< pas notre fichier, coupé ou modifié : rien n'a changé
    other_model, ///< d'une autre imprimante : rien n'a changé
    partial, ///< clé retirée en route : une partie seulement, l'imprimante doit redémarrer aussi
};

/// Fil de l'interface, hors impression
Result write_file();
/// Lu en entier et contrôlé d'abord ; ok : enregistré, l'imprimante doit redémarrer
Result read_file();

} // namespace od3d::config_clone
