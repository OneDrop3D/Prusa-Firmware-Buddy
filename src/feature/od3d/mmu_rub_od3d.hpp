/// @file
/// OneDrop3D (T188) : test de frottement du MMU (Atelier › Réglages du MMU › Test de frottement ;
/// PLAN_2026-12-16_mmu-frottement.md). Retour du 16/12 : « des fois le MMU, en changeant de couleur, il frotte ».
///
/// `M2007 P<emplacement 0-4> [N<cycles 5-100>]` : N fois le test de chargement de Prusa (M1704, MMU2::loading_test, sans
/// le modifier), à froid : le MMU pousse le filament jusqu'aux engrenages de l'extrudeur, puis le ramène ; ni chauffe ni
/// purge, le filament ne change pas. Vitesse de poulie en service (N4), aucun registre du MMU écrit. Par cycle : erreur,
/// réessais cachés, temps passé dans trois phases du MMU (mmu_rub_math_od3d.hpp) ; « J'entends frotter » (l'écran) note
/// le cycle et la phase du moment. Avant chaque cycle, les vérifications de N4 (mmu_speed::refusal). Arrêt au premier
/// cycle avec une erreur (le test de Prusa l'a déjà réglée avec l'utilisateur), ou si le filament n'est pas revenu au MMU ;
/// « Arrêter » entre deux cycles. Résultat en mémoire vive seulement.
#pragma once

#include "mmu_rub_math_od3d.hpp"

#include <array>
#include <cstdint>

namespace od3d::mmu_rub {

enum class Result : uint8_t {
    none, ///< pas de test depuis le démarrage
    running,
    done, ///< tous les cycles faits
    stopped, ///< arrêt demandé (ou coupure de courant) : le filament est rangé dans le MMU
    error, ///< arrêt au cycle de la première erreur (compté dans done)
    not_back, ///< arrêt : après le cycle done, le filament n'est pas revenu au MMU (capteur de l'extrudeur ou FINDA)
    refused_printing,
    refused_mmu, ///< MMU absent, désactivé ou pas prêt, emplacement invalide
    refused_sensor, ///< capteur de l'extrudeur absent, désactivé, non calibré ou en panne
    refused_extruder, ///< filament dans l'extrudeur
    refused_selector, ///< filament dans le sélecteur (FINDA)
};

/// Lu par l'interface pendant le test (comme mmu_speed::last() : revision() dit quand il change)
struct Measurement {
    Result result = Result::none;
    uint8_t slot = 0;
    uint8_t cycles = 0; ///< demandés
    uint8_t done = 0; ///< cycles faits, celui de l'erreur compris
    uint8_t errors = 0;
    uint8_t retries = 0; ///< réessais cachés (échecs de chargement sans écran d'erreur)
    Phase phase = Phase::other; ///< phase du MMU en ce moment (pendant un cycle)
    uint8_t marked = 0; ///< « J'entends frotter » notés
    std::array<Mark, max_marks> marks {};
    Report report {}; ///< analyse des cycles faits, écrite à la fin
};

const Measurement &last();
uint16_t revision();
bool is_running();

/// Interface : « J'entends frotter ». Le fil de Marlin le note au prochain tour de idle(), avec le cycle et la phase
void mark();

/// Interface : arrêt entre deux cycles (moins de 30 s)
void request_stop();

/// Fil de Marlin (M2007 P) : bloquant, tout le test ; cycles borné à min_cycles..max_cycles
Result measure(uint8_t slot, uint8_t cycles);

/// Fil de Marlin, à chaque tour de idle() (marlin_server cycle) : temps des phases, « J'entends frotter »
void step();

} // namespace od3d::mmu_rub
