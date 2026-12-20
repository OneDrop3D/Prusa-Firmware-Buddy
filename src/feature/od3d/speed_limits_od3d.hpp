/// @file
/// OneDrop3D (T228) : « Limites de vitesse » (Réglages › Impression), 3 niveaux. Un niveau est un plafond : il laisse passer
/// ce que le fichier demande (M203, M201), il n'accélère pas un fichier qui ne demande rien de plus que Prusa. CORE One
/// seulement. Le mode Silencieux garde ses limites ; un fichier stylo reste toujours au niveau de Prusa.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace od3d::speed_limits {

enum class Level : uint8_t {
    prusa, ///< comme Prusa (par défaut)
    more, ///< un peu débridé
    full, ///< « Personne n'y croit » : jusqu'à HWLIMIT_NORMAL_*
    count,
};

struct Ceiling {
    float feedrate; ///< [mm/s], par moteur X/Y
    uint32_t acceleration; ///< [mm/s²]
};

inline constexpr std::array<Ceiling, std::size_t(Level::count)> ceilings { { { 350.f, 10000 }, { 450.f, 15000 }, { 600.f, 25000 } } };

/// Valeur enregistrée → niveau ; une valeur inconnue (version plus récente, fichier abîmé) : le niveau de Prusa
constexpr Level level_of(uint8_t raw) {
    return raw < std::to_underlying(Level::count) ? Level(raw) : Level::prusa;
}

constexpr const Ceiling &ceiling(Level l) {
    return ceilings[std::to_underlying(l)];
}

// ---- Firmware (speed_limits_od3d.cpp) ----

/// Gardé en RAM : le planificateur le lit à chaque M204, jamais sous le verrou des réglages (comme heat_soak)
Level level();

/// Vaut dès la prochaine commande qui touche aux limites (M201, M203, M204) : en pratique, la prochaine impression
void set_level(Level l);

} // namespace od3d::speed_limits
