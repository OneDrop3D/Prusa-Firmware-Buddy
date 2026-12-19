/// @file
/// OneDrop3D (18/12 puis 19/12, demandes de l'utilisateur) : ventilateur de la tête, buse froide. Prusa le coupe quand la
/// buse est sous 45 °C, puis le relance à fond une seconde dès que la barrière thermique atteint sa consigne (35 ou 36 °C) :
/// tête tiède à l'arrêt, un petit coup toutes les quelques dizaines de secondes. Ici, arrêté et buse froide, il attend
/// 44 °C, ou 3 °C au-dessus d'une consigne plus haute (ABS, PC). Une fois lancé, après une impression surtout, il tourne
/// jusqu'à ce que la barrière soit redescendue à sa consigne. Buse au-dessus de 45 °C : la régulation de Prusa, inchangée.
#pragma once

#include <algorithm>
#include <cstdint>

namespace od3d::heatbreak_start {

inline constexpr float start_c = 44.f;
inline constexpr float extra_c = 3.f;
inline constexpr float cold_nozzle_c = 45.f; ///< au-dessus : Prusa décide, sur toutes les imprimantes

/// Ventilateur arrêté : attendre encore ? Température illisible (NAN) : faux, Prusa décide
constexpr bool wait(float heatbreak_c, int16_t target_c, float nozzle_c) {
    return nozzle_c <= cold_nozzle_c && heatbreak_c < std::max(start_c, float(target_c) + extra_c);
}

/// Ventilateur lancé : pas d'arrêt au-dessus de la consigne (la régulation le coupait plus haut quand la barrière
/// refroidit vite, et il ne repartirait qu'à 44 °C)
constexpr bool must_cool(bool running, float heatbreak_c, int16_t target_c) {
    return running && heatbreak_c > float(target_c);
}

} // namespace od3d::heatbreak_start
