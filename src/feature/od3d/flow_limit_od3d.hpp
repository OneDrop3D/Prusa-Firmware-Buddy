/// @file
/// OneDrop3D (F5) : limite de débit appliquée par le planificateur de Marlin. Écrite par spool_calib_od3d
/// (refresh_flow_limit), suspendue pendant les mesures (measure_session_od3d), lue par Planner::_populate_block.
/// Elle ne fait que réduire la vitesse d'un mouvement d'impression (E en avant avec XY) dont le filament irait plus
/// vite qu'elle ; jamais l'augmenter.
#pragma once

#include <atomic>
#include <cstdint>

namespace od3d::flow_limit {

/// Vitesse maximale du filament [mm/s] mesurée pour la bobine chargée ; 0 : pas de mesure, pas de limite
inline std::atomic<float> e_speed_mm_s = 0.f;

/// « Limiter au débit mesuré » actif : la limite vaut à toute vitesse
inline std::atomic<bool> always = false;

/// Une mesure par la cellule de charge est en cours : pas de limite
inline std::atomic<bool> suspended = false;

/// IMP-202 : la limite vaut avec le réglage, et d'office au-dessus de 100 % de vitesse (modes rapides, vitesse à la
/// main) : un fichier tranché à 15 mm³/s en demanderait 37,5 en Ultra rapide
constexpr bool applies(bool always, int16_t feedrate_percent) {
    return always || feedrate_percent > 100;
}

/// Limite en vigueur [mm/s de filament] à la vitesse feedrate_percent [%] ; 0 : aucune
inline float planner_limit(int16_t feedrate_percent) {
    if (suspended.load(std::memory_order_relaxed) || !applies(always.load(std::memory_order_relaxed), feedrate_percent)) {
        return 0.f;
    }
    return e_speed_mm_s.load(std::memory_order_relaxed);
}

} // namespace od3d::flow_limit
