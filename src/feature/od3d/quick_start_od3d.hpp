/// @file
/// OneDrop3D (T213) : départ rapide (M2030). Le fichier donne les températures ; l'imprimante enchaîne chauffes, origine,
/// nettoyage de la buse, palpage et attente avant la purge, avec les G28 et G29 de Prusa. Gagne le temps du nettoyage (fait
/// pendant la fin de chauffe du plateau), une partie de la dernière montée de la buse (pendant les points palpés près de la
/// purge) et, extrudeur vide, le chargement du premier T (pendant le reste de cette montée).
/// Pur (testé dans tests/unit/feature/od3d) ; les étapes sont dans marlin_stubs/M2030_od3d.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

#include <option/has_od3d_quick_start.h>

namespace od3d::quick_start {

/// Températures du fichier [°C]
struct Temps {
    int16_t bed;
    int16_t nozzle; ///< d'impression
    int16_t probe; ///< de la buse pendant le palpage de la pièce
    std::optional<int16_t> chamber;

    constexpr bool operator==(const Temps &) const = default;
};

/// M302 S155 du profil : plus froid, le filament ne recule plus et le plastique dur fausse le contact
inline constexpr int16_t probe_min = 155;

/// Rien si une température manque ou sort des limites de la machine : le départ est refusé, jamais fait à moitié
constexpr std::optional<Temps> read(std::optional<int16_t> bed, std::optional<int16_t> nozzle, std::optional<int16_t> probe, std::optional<int16_t> chamber,
    int16_t bed_max, int16_t nozzle_max) {
    if (!bed || !nozzle || !probe || *bed < 0 || *bed > bed_max || *probe < probe_min || *probe > *nozzle || *nozzle > nozzle_max || chamber.value_or(0) < 0) {
        return std::nullopt;
    }
    return Temps { *bed, *nozzle, *probe, chamber };
}

enum class Step : uint8_t {
    heat, ///< plateau, chambre et buse (palpage) lancés ensemble
    home, ///< origine, dès que la buse est à la température de palpage
    bed_near, ///< plateau presque prêt : il reste le temps de nettoyer la buse
    clean,
    bed, ///< fin de chauffe du plateau
    soak, ///< absorption de chaleur, selon le réglage
    probe, ///< palpage de la pièce, buse à la température de palpage
    purge_zone, ///< filament reculé, buse lancée vers sa température d'impression, palpage près de la purge
    mesh, ///< calcul du maillage
    park, ///< place de la purge
    nozzle, ///< attente de la température d'impression, filament remis ; extrudeur vide : laissée au M109 après le T
};

/// Palpage jusqu'à cette température (PLA, PETG, ASA…) : la buse ne coule presque pas, elle est nettoyée avant l'absorption
inline constexpr int16_t cool_probe_max = 170;

/// Étapes dans l'ordre. nozzle_c : température de la buse avant et pendant le palpage. Plus chaude (flexibles, PC, PA, ou
/// gardée chaude après une mesure automatique du PA) : elle coulerait pendant l'absorption, elle est nettoyée juste avant le
/// palpage, comme dans le départ de PrusaSlicer
constexpr std::array<Step, 11> order(int16_t nozzle_c) {
    using enum Step;
    if (nozzle_c > cool_probe_max) {
        return { heat, home, bed_near, bed, soak, clean, probe, purge_zone, mesh, park, nozzle };
    }
    return { heat, home, bed_near, clean, bed, soak, probe, purge_zone, mesh, park, nozzle };
}

/// Temps prévu pour nettoyer la buse. shortcut: fixe ; à régler d'après la colonne clean_s d'OD3D_PLAN.CSV
inline constexpr uint32_t clean_lead_ms = 20'000;

/// Temps de chauffe restant du plateau, d'après sa vitesse des dernières secondes
struct BedEta {
    static constexpr uint32_t unknown = std::numeric_limits<uint32_t>::max();
    static constexpr uint32_t window_ms = 8'000;
    static constexpr float ready_c = 1.f; ///< TEMP_BED_WINDOW : M190 le tient pour chaud

    std::optional<uint32_t> from_ms {};
    float from_c = 0;
    float c_per_ms = 0; ///< 0 : pas encore mesurée

    /// À appeler souvent ; 0 : prêt (ou éteint, ou trop chaud : M190 S n'attend pas qu'il refroidisse)
    constexpr uint32_t left_ms(uint32_t now_ms, float now_c, float target_c) {
        if (!from_ms || now_ms - *from_ms >= window_ms) {
            if (from_ms) {
                c_per_ms = (now_c - from_c) / float(now_ms - *from_ms);
            }
            from_ms = now_ms;
            from_c = now_c;
        }
        const float missing = target_c - now_c;
        if (missing <= ready_c) {
            return 0;
        }
        return c_per_ms > 0 ? uint32_t(std::min(missing / c_per_ms, 3.6e6f)) : unknown;
    }
};

// ---- Firmware (M2030_od3d.cpp, fil de Marlin) ----

#if HAS_OD3D_QUICK_START()
/// PrintInit
void on_print_start();

/// Reprise après une pause : vrai, une seule fois, si elle a interrompu M2030 ; le fichier reprend alors à M2030 et non à
/// la commande suivante (media_print_loop)
bool take_replay();
#else
inline void on_print_start() {}
inline bool take_replay() { return false; }
#endif

} // namespace od3d::quick_start
