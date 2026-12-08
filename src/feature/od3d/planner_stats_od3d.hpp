/// @file
/// OneDrop3D (08/12, « plus rapide », et le tweet de Marlin sur le .bgcode : garder le planificateur rempli avec de
/// petits segments) : bilan de la file des mouvements de chaque impression, une ligne ajoutée à /usb/OD3D_PLAN.CSV à
/// sa fin (finie ou arrêtée), pour mesurer sur une vraie impression avant de changer quoi que ce soit. Compteurs de
/// Prusa (PreciseStepping ; ses métriques stp_stall, plan_cnt et plan_unopt ne partent que par le réseau) :
/// - blocks : mouvements exécutés ;
/// - unoptimized : partis avant que le planificateur ait fini de régler leur vitesse (file trop courte : la tête
///   ralentit pour pouvoir s'arrêter au bout du bloc) ; aussi, normalement, juste avant chaque synchronisation ;
/// - stalls : la file s'est vidée pendant un mouvement ; chaque attente du G-code (M109, M190, G28, G29, M400…) en
///   compte une : quelques dizaines par impression sont normales, des centaines ou plus montrent une famine.
/// Partie pure (différence, pour mille) testée seule.
#pragma once

#include <cstdint>

namespace od3d::planner_stats {

struct Counts {
    uint32_t blocks = 0;
    uint32_t unoptimized = 0;
    uint32_t stalls = 0;

    constexpr bool operator==(const Counts &) const = default;
};

/// Écart entre deux relevés (compteurs croissants, débordement compris)
constexpr Counts operator-(const Counts &a, const Counts &b) {
    return { a.blocks - b.blocks, a.unoptimized - b.unoptimized, a.stalls - b.stalls };
}

/// Part des blocs partis non optimisés [‰], 0 sans bloc
constexpr uint32_t unoptimized_permille(const Counts &c) {
    return c.blocks ? uint32_t(uint64_t(c.unoptimized) * 1000 / c.blocks) : 0;
}

/// Fil de Marlin, au départ de l'impression : relevé des compteurs
void on_print_start();

/// Fil de Marlin, à la fin de l'impression : une ligne ajoutée à /usb/OD3D_PLAN.CSV (rien sans clé ni mouvement)
void on_print_end(bool finished);

} // namespace od3d::planner_stats
