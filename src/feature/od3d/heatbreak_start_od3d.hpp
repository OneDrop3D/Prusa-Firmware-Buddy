/// @file
/// OneDrop3D (18/12, accord de l'utilisateur) : démarrage du ventilateur de la tête, buse froide. Prusa le coupe quand la
/// buse est sous 45 °C, puis le relance à fond une seconde dès que la barrière thermique atteint sa consigne (36 °C) :
/// tête tiède à l'arrêt, un petit coup toutes les quelques dizaines de secondes. Ici, arrêté et buse froide, il attend
/// 3 °C de plus (39 °C). Une fois lancé, ou buse au-dessus de 45 °C : la régulation de Prusa, inchangée.
#pragma once

#include <cstdint>

namespace od3d::heatbreak_start {

inline constexpr float extra_c = 3.f;

/// Ventilateur arrêté : attendre encore ? Température illisible (NAN) : faux, Prusa décide
constexpr bool wait(float heatbreak_c, int16_t target_c, float nozzle_c, float always_on_nozzle_c) {
    return nozzle_c <= always_on_nozzle_c && heatbreak_c < float(target_c) + extra_c;
}

} // namespace od3d::heatbreak_start
