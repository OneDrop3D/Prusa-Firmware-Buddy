/// @file
/// OneDrop3D (F22) : carte des vitesses critiques (VFA) mesurée par l'accéléromètre de l'input shaper (M1993).
///
/// Pour chaque axe (X puis Y) et chaque vitesse de 20 à 200 mm/s par pas de 5, la tête fait un aller et un retour à
/// vitesse constante depuis un même bout (sweep_from : sans recentrage entre deux vitesses, ensemble centré sur le
/// plateau) ; l'énergie vibratoire (moyenne quadratique de l'accélération après un
/// passe-haut, speed_map_math_od3d.hpp) n'est mesurée que dans la partie à vitesse constante, repérée par la position
/// réelle des moteurs. Les vitesses dont l'énergie ressort nettement de celle de leurs voisines sont « à éviter ».
///
/// Les résultats restent en mémoire jusqu'au redémarrage ; l'interface les lit pendant la mesure (barres en direct).
#pragma once

#include "speed_map_math_od3d.hpp"

#include <array>
#include <cstdint>

namespace od3d::speed_map {

inline constexpr float speed_start = 20.f; ///< mm/s
inline constexpr float speed_step = 5.f;
/// 20 à 200 mm/s depuis le 31/12 (80 avant) : les parois visibles s'impriment jusqu'à 200, et les VFA des courroies (une dent
/// tous les 2 mm : v / 2 Hz) restent bien en dessous de la limite de l'accéléromètre. Fréquence des pas complets des moteurs : 12,5 × v Hz sur la CORE One (moteurs de 400
/// pas, 8 micro-pas, 100 micro-pas/mm ; 12,7 × v avec les courroies 1,5GT de la Gen2), 6,25 × v sur la CORE One L (200 pas,
/// 16 micro-pas). L'accéléromètre (~1 344 Hz) ne voit que les vibrations sous 672 Hz : sur la CORE One, celle des pas lui
/// échappe au-dessus de 53 mm/s (affaiblie et repliée), d'où reliable_speed() ; la moitié (6,25 × v) reste visible
/// jusqu'à 107. Rien n'est calculé de ces fréquences : les vitesses sont mesurées, et les barres montrées jusqu'à 200. Le pas de
/// 5 mm/s garde des voisines de chaque côté pour la base locale.
inline constexpr size_t speed_count = 37;
inline constexpr float speed_end = speed_start + (speed_count - 1) * speed_step;
static_assert(speed_end == 200.f);

/// Vitesse la plus haute de la carte où l'accéléromètre voit encore la vibration des pas complets : 50 mm/s sur la CORE
/// One, 105 sur la CORE One L. Au-dessus, une vitesse sans barre haute n'est pas forcément bonne
float reliable_speed();

inline constexpr uint8_t axis_count = 2; ///< X, Y

/// Seuil des vitesses critiques : énergie au-dessus de critical_factor × leur base locale (find_critical())
inline constexpr float critical_factor = 1.5f;
inline constexpr size_t max_critical = 5;

enum class Status : uint8_t {
    idle,
    running,
    done,
    stopped, ///< annulée depuis l'écran
    printing, ///< refusé : une impression est en cours
    hot_nozzle, ///< refusé : buse au-dessus de 50 °C (l'accéléromètre se fixe sur l'extrudeur)
    no_accelerometer,
    failed, ///< l'accéléromètre a cessé de répondre
    not_homed,
    no_room, ///< pas assez de course autour du centre
    no_dock, ///< INDX, refusé sans bouger : aucune tête prise ni dock calibré (accel::head_available)
};

struct Map {
    std::array<std::array<float, speed_count>, axis_count> rms {}; ///< m/s², NAN si la mesure est trop courte
    std::array<uint8_t, axis_count> points {}; ///< vitesses déjà mesurées par axe
};

/// Corps de M1993 : bloque jusqu'à la fin de la mesure ou jusqu'à request_stop()
void run();

/// Demande l'arrêt (appelable depuis l'interface) ; il prend effet à la fin du passage en cours (1 s au plus)
void request_stop();

/// Démarrage : vitesses à éviter gardées et réglage (wall_speed_od3d.hpp)
void load_wall_speeds();
void set_wall_speeds(bool on);

bool is_running();
Status status();

/// Axe en cours de mesure (0 : X, 1 : Y)
uint8_t current_axis();

/// Avancement de 0 à 100
uint8_t progress_percent();

uint16_t run_count();
uint16_t revision();

const Map &last();

/// Vitesses critiques d'un axe de la carte (indices dans rms, du plus fort au plus faible) ; rend leur nombre
size_t critical(const Map &map, uint8_t axis, std::span<uint8_t> out);

inline constexpr float max_nozzle_temperature = 50.f;

} // namespace od3d::speed_map
