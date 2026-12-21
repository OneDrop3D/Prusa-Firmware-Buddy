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
/// M1 (10/12, PLAN_PERFORMANCES.md §2.2) : la même ligne dit aussi où part le temps du départ (Timeline). On lit
/// l'horloge et les étapes que Prusa annonce déjà à l'écran (print_status_message) ; rien n'est commandé.
/// S3 (17/12) : bed_bump_um, la plus grande hauteur d'un point du plateau palpé au-dessus de ses voisins, signalée ou non
/// (mesh_memory_math_od3d.hpp, find_bump ; bed_bump_kept : 1 comparé au maillage gardé) : de quoi régler les seuils.
/// S2 (17/12) : e_skips, les sauts de l'extrudeur vus par le détecteur de Prusa pendant qu'il pousse, et e_front_max, le
/// plus fort front de la force, dans l'unité de son seuil (e_skips_od3d.hpp).
/// T234 (21/12) : origin_checks, origin_failed, origin_fixed et origin_um, l'origine X/Y vérifiée en mode Soigné : arrêts
/// faits, sans mesure sûre, décalages corrigés, et le plus grand (origin_check_od3d.hpp).
/// Partie pure (différence, pour mille, Timeline) testée seule.
#pragma once

#include <array>
#include <cstddef>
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

/// Étapes annoncées par Prusa pendant l'impression (print_status_message), regroupées
enum class Phase : uint8_t {
    none, ///< rien d'annoncé : mouvements, purge, impression ; aussi M117 et les messages de Marlin
    heat, ///< attente de la buse, du plateau ou de la chambre
    soak, ///< absorption de chaleur (G29 G)
    home, ///< prise d'origine et ses reprises
    probe, ///< palpage du plateau
    clean, ///< nettoyage de la buse
    other, ///< autre étape annoncée (attente G4, détection de la plaque…)
};
inline constexpr size_t phase_count = 7;

/// Chronomètre d'une impression, nourri toutes les ~250 ms. Le départ finit à la fin de sa dernière étape annoncée ou
/// de son dernier changement d'outil, suivie de quiet_end_ms sans rien (la purge n'est pas annoncée : elle est après).
struct Timeline {
    static constexpr uint32_t quiet_end_ms = 30000;

    std::array<uint32_t, phase_count> phase_ms {}; ///< par étape, pendant le départ [ms] ; none n'est pas compté
    uint32_t start_ms = 0; ///< du début de l'impression à la fin du départ [ms]
    uint32_t later_ms = 0; ///< étapes annoncées après le départ (chauffe entre deux matières, reprise…) [ms]
    uint32_t toolchange_ms = 0; ///< changements d'outil du MMU, départ compris [ms]
    uint32_t elapsed_ms = 0;
    uint32_t quiet_ms = 0; ///< depuis la dernière étape ou le dernier changement d'outil
    bool seen = false; ///< une étape ou un changement d'outil a déjà eu lieu
    bool done = false; ///< départ fini

    /// dt_ms viennent de passer dans phase ; toolchange : un changement d'outil du MMU était en cours
    constexpr void add(uint32_t dt_ms, Phase phase, bool toolchange) {
        elapsed_ms += dt_ms;
        toolchange_ms += toolchange ? dt_ms : 0;
        const bool busy = phase != Phase::none || toolchange;
        if (done) {
            later_ms += phase != Phase::none ? dt_ms : 0;
            return;
        }
        if (phase != Phase::none) {
            phase_ms[size_t(phase)] += dt_ms;
        }
        if (busy) {
            seen = true;
            quiet_ms = 0;
            start_ms = elapsed_ms;
        } else if (seen && (quiet_ms += dt_ms) >= quiet_end_ms) {
            done = true;
        }
    }

    /// Temps d'une étape du départ en secondes, arrondi
    constexpr uint32_t seconds(Phase phase) const {
        return (phase_ms[size_t(phase)] + 500) / 1000;
    }
};

/// Fil de Marlin, au départ de l'impression : relevé des compteurs
void on_print_start();

/// Fil de Marlin, à chaque tour de idle() (marlin_server cycle) : chronomètre des étapes pendant l'impression
void step();

/// Fil de Marlin, à la fin de l'impression : une ligne ajoutée à /usb/OD3D_PLAN.CSV (rien sans clé ni mouvement)
void on_print_end(bool finished);

} // namespace od3d::planner_stats
