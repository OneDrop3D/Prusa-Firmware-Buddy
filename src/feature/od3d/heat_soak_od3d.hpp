/// @file
/// OneDrop3D (08/12, « une option pour désactiver l'absorption de chaleur du plateau et de la buse ») : attentes de
/// stabilisation des chauffes, coupables dans Réglages › Impression. Plateau : `G29 G` du G-code de départ (absorption
/// de chaleur du cadre, ~2,5 min à 60 °C, jusqu'à ~10 min à 100 °C) et les 5 s de M190 ; buse : les 5 s de chaque M109
/// (1 s sur l'INDX). Les fenêtres de ±1 °C et toutes les protections thermiques restent. Config_store « OD3D Heat Soak
/// Off » : 0 (par défaut) = comme Prusa.
#pragma once

#include <cstdint>

namespace od3d::heat_soak {

/// Bits de « OD3D Heat Soak Off » : l'attente est coupée
enum Off : uint8_t {
    bed_off = 1 << 0, ///< `G29 G` repart tout de suite, M190 sans stabilisation
    nozzle_off = 1 << 1, ///< M109 (et toute attente de « température atteinte ») sans stabilisation
};

/// Durée de stabilisation [ms] : celle de Prusa [s], ou 0 si l'attente est coupée
constexpr uint32_t residency_ms(uint32_t prusa_s, uint8_t off, Off bit) {
    return (off & bit) ? 0 : prusa_s * 1000;
}

/// Les bits avec l'attente `bit` coupée (true) ou rétablie (false)
constexpr uint8_t with(uint8_t off, Off bit, bool cut) {
    return cut ? uint8_t(off | bit) : uint8_t(off & ~bit);
}

// ---- Firmware (heat_soak_od3d.cpp) ----

/// IMP-303 : les bits du réglage, gardés en RAM. La régulation de la buse les lit 6 fois par seconde dans le fil de
/// Marlin : jamais sous le verrou des réglages, qu'une écriture en cours tiendrait jusqu'à sa fin
uint8_t off();

/// Écrit le réglage et sa copie en RAM (les écrans passent par ici)
void set_off(uint8_t bits);

} // namespace od3d::heat_soak
