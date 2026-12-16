/// @file
/// OneDrop3D (T188) : test de frottement du MMU, analyse des cycles (PLAN_2026-12-16_mmu-frottement.md §4), sans lecture
/// de l'imprimante (testé dans tests/unit/feature/od3d).
///
/// Un cycle = le test de chargement de Prusa (M1704, à froid) : le MMU pousse le filament jusqu'aux engrenages de
/// l'extrudeur, puis le ramène. Le temps passé dans trois phases du MMU est relu à chaque tour de idle() (±0,2 s).
#pragma once

#include "mmu_speed_math_od3d.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace od3d::mmu_rub {

/// Phase du MMU, dite en mots simples à l'écran. Les trois premières sont chronométrées
enum class Phase : uint8_t {
    selector, ///< P5 FeedingToFinda : le filament entre dans le sélecteur
    extruder, ///< P28 FeedingToFSensor : avance lente jusqu'au capteur de l'extrudeur ; elle s'allonge quand le filament
              ///< a glissé pendant l'avance rapide dans le tube (comme mmu_speed::slip_ms)
    unload, ///< P3 UnloadingToFinda : retour vers le MMU
    tube, ///< P6 FeedingToBondtech : avance rapide dans le tube (longueur fixe : pas chronométrée)
    other, ///< le reste : galet, recul, mouvements de l'extrudeur, attente
};
inline constexpr uint8_t timed = 3; ///< phases chronométrées : selector, extruder, unload
inline constexpr uint8_t phases = 5;
inline constexpr uint8_t columns = timed + 1; ///< temps d'un cycle : les phases chronométrées, puis le cycle entier

inline constexpr uint8_t min_cycles = 5; ///< aussi le minimum pour un verdict de glissement
inline constexpr uint8_t max_cycles = 100;
inline constexpr uint8_t default_cycles = 25;
inline constexpr uint8_t max_marks = 32; ///< « J'entends frotter » notés au plus

/// Cycle irrégulier dans une phase : son temps dépasse la médiane de la phase de plus que ce seuil [ms].
/// shortcut: seuils tirés de N4 (avance lente : slip_ms, 20 mm à 20 mm/s) et du bruit de lecture (±0,2 s par bout pour
/// les deux autres), pas de séries réelles ; à revoir avec les premiers tests sur la machine
inline constexpr std::array<uint16_t, timed> irregular_ms { 600, uint16_t(mmu_speed::slip_ms), 600 };

/// Temps d'un cycle [ms] : chaque phase chronométrée, puis le cycle entier ([timed])
using Times = std::array<uint16_t, columns>;

/// « J'entends frotter » : le cycle (1 à max_cycles) et la phase du MMU à ce moment
struct Mark {
    uint8_t cycle = 0;
    Phase phase = Phase::other;
};

struct PhaseStats {
    uint16_t min = 0, median = 0, max = 0; ///< [ms]
    uint8_t irregular = 0; ///< cycles au-dessus de la médiane + irregular_ms
};

/// Un seul verdict, le premier qui s'applique dans cet ordre
enum class Verdict : uint8_t {
    error, ///< une erreur du MMU ou de l'imprimante : le test s'est arrêté
    slip_load, ///< à l'aller : entrée dans le sélecteur ou arrivée à l'extrudeur irrégulière
    slip_unload, ///< au retour vers le MMU, irrégulier
    retries, ///< des réessais cachés (chargement repris sans écran d'erreur)
    clean, ///< rien d'anormal
    too_few, ///< moins de min_cycles cycles mesurés et rien d'autre : pas de quoi juger
};

struct Report {
    std::array<PhaseStats, columns> stats {}; ///< [timed] : le cycle entier, sans seuil (jamais irrégulier)
    uint8_t measured = 0; ///< cycles dans les statistiques
    Verdict verdict = Verdict::too_few;
    bool advise_prusa_speed = false; ///< plus vite que Prusa et pas « rien d'anormal » : proposer 95 mm/s
    std::array<uint8_t, phases> marks {}; ///< « J'entends frotter » par phase
    Phase most_marked = Phase::selector; ///< la phase la plus citée (la première en cas d'égalité) ; sans objet sans marque
};

/// Minimum, médiane (moyenne des deux du milieu pour un nombre pair), maximum de v (trié ici), et les temps au-dessus de
/// la médiane + threshold
inline PhaseStats stats_of(std::span<uint16_t> v, uint16_t threshold) {
    PhaseStats s;
    if (v.empty()) {
        return s;
    }
    std::ranges::sort(v);
    const size_t n = v.size();
    s.min = v.front();
    s.max = v.back();
    s.median = n % 2 ? v[n / 2] : uint16_t((uint32_t(v[n / 2 - 1]) + v[n / 2]) / 2);
    s.irregular = uint8_t(std::ranges::count_if(v, [&](uint16_t t) { return uint32_t(t) > uint32_t(s.median) + threshold; }));
    return s;
}

/// cycles : temps des cycles sans erreur ni réessai. Un cycle avec un réessai caché refait ses phases (déchargement puis
/// rechargement) : ses temps ne se comparent pas aux autres, il ne compte que dans retries. speed : vitesse de la poulie
/// en service [mm/s]
inline Report analyse(std::span<const Times> cycles, uint8_t errors, uint8_t retries, std::span<const Mark> marks, uint8_t speed) {
    Report r;
    r.measured = uint8_t(std::min<size_t>(cycles.size(), max_cycles));
    std::array<uint16_t, max_cycles> v;
    for (uint8_t p = 0; p < columns; ++p) {
        for (uint8_t i = 0; i < r.measured; ++i) {
            v[i] = cycles[i][p];
        }
        r.stats[p] = stats_of(std::span(v.data(), r.measured), p < timed ? irregular_ms[p] : uint16_t(UINT16_MAX));
    }
    const bool judged = r.measured >= min_cycles; // pas de verdict de glissement sous min_cycles cycles
    const auto irregular = [&](Phase p) { return judged && r.stats[uint8_t(p)].irregular; };
    r.verdict = errors                                             ? Verdict::error
        : irregular(Phase::selector) || irregular(Phase::extruder) ? Verdict::slip_load
        : irregular(Phase::unload)                                 ? Verdict::slip_unload
        : retries                                                  ? Verdict::retries
        : judged                                                   ? Verdict::clean
                                                                   : Verdict::too_few;
    r.advise_prusa_speed = speed > mmu_speed::prusa_speed && r.verdict != Verdict::clean && r.verdict != Verdict::too_few;
    for (const Mark &m : marks) {
        ++r.marks[std::min<uint8_t>(uint8_t(m.phase), phases - 1)];
    }
    r.most_marked = Phase(std::ranges::max_element(r.marks) - r.marks.begin());
    return r;
}

} // namespace od3d::mmu_rub
