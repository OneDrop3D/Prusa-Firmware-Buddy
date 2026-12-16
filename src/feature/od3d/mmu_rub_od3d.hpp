/// @file
/// OneDrop3D (T188) : test de frottement du MMU (Atelier › Réglages du MMU › Test de frottement ;
/// PLAN_2026-12-16_mmu-frottement.md). Retour du 16/12 : « des fois le MMU, en changeant de couleur, il frotte ».
///
/// `M2007 P<emplacement 0-4> [N<cycles 6-100>]` : N fois le test de chargement de Prusa (M1704, MMU2::loading_test, sans
/// le modifier), à froid : le MMU pousse le filament jusqu'aux engrenages de l'extrudeur, puis le ramène ; ni chauffe ni
/// purge, la bobine ne change pas. Vitesse de poulie en service (N4), aucun registre du MMU écrit. Chaque cycle est
/// suivi (phases du MMU, entrées en P5, écran d'erreur) puis classé (mmu_rub_math_od3d.hpp) : le 1er n'est pas
/// chronométré ; une reprise cachée du chargement est comptée et le test continue ; l'écran d'erreur du MMU l'arrête.
/// « J'entends frotter » (l'écran) note le cycle et la phase. Avant chaque cycle, les vérifications de N4
/// (mmu_speed::refusal) : filament pas revenu au MMU, arrêt. « Arrêter » entre deux cycles. Mémoire vive seulement.
#pragma once

#include "mmu_rub_math_od3d.hpp"

#include <cstdint>

namespace od3d::mmu_rub {

enum class Result : uint8_t {
    none, ///< pas de test depuis le démarrage
    running,
    done, ///< tous les cycles faits
    stopped, ///< arrêt demandé (ou coupure de courant), filament vu revenu au MMU
    error, ///< arrêt au cycle de l'écran d'erreur (compté dans done)
    not_back, ///< arrêt : après le cycle done, le filament n'est pas revenu au MMU (capteur de l'extrudeur ou FINDA)
    refused_printing,
    refused_mmu, ///< MMU absent, désactivé ou pas prêt (M2007 refuse lui-même un emplacement invalide)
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
    uint8_t retries = 0; ///< reprises cachées du chargement
    Phase phase = Phase::other; ///< phase du MMU en ce moment (pendant un cycle)
    Marks marks {}; ///< « J'entends frotter »
    Report report {}; ///< analyse des cycles faits, écrite à la fin

    /// C5, N5 : un refus en route interrompt le test, l'écran le dit à la place du verdict. Après le dernier cycle, un refus
    /// (MMU ou capteur illisibles : le retour du filament n'a pas pu être vérifié) laisse le verdict du test complet, le
    /// refus va dans la note. not_back n'est pas un refus : il passe avant les deux
    constexpr bool interrupted() const {
        const bool refused = result == Result::refused_printing || result == Result::refused_mmu || result == Result::refused_sensor
            || result == Result::refused_extruder || result == Result::refused_selector;
        return refused && done < cycles;
    }
};

const Measurement &last();
uint16_t revision();
bool is_running();
/// « Arrêter » demandé, pas encore pris en compte (C7)
bool stopping();

/// Interface : « J'entends frotter ». Le fil de Marlin le note au prochain tour de idle(), avec le cycle et la phase
void mark();

/// Interface : arrêt entre deux cycles (moins de 30 s)
void request_stop();

/// Fil de Marlin (M2007 P) : bloquant, tout le test ; slot de 0 à 4 ; cycles borné à min_cycles..max_cycles
Result measure(uint8_t slot, uint8_t cycles);

/// Fil de Marlin, à chaque tour de idle() (marlin_server cycle) : phase du MMU, écran d'erreur, « J'entends frotter »
void step();

} // namespace od3d::mmu_rub
