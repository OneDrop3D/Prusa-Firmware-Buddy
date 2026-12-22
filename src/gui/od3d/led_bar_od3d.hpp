/// @file
/// OneDrop3D (retour du 17/12) : la barre LED aux couleurs du filament — ce que l'interface lit de l'imprimante pour elle
/// (règles et dessin : feature/od3d/led_bar_math_od3d.hpp). Appelé par LEDManager::update() et StatusLedsHandler, dans la
/// tâche de l'écran, 25 fois par seconde au plus : des lectures de variables et des entiers, aucune allocation.
/// Les LED coupées, la veille et l'atténuation gardent leur effet ; un M150 du G-code aussi.
#pragma once

#include <array>
#include <atomic>
#include <fsm/filament_change_phases.hpp>
#include <optional>
#include <span>
#include <utils/led_color.hpp>

namespace od3d::led_bar {

struct Frame {
    std::array<leds::ColorRGBW, 3> bar; ///< la barre sous l'écran
    leds::ColorRGBW bed; ///< le bandeau sous le plateau : une seule couleur, sans animation (chaque changement passe par Modbus)
};

/// Ce qu'il faut montrer à la place de prusa ; prusa lui-même pour un signal, au repos, ou réglage « Comme Prusa »
Frame frame(std::span<const leds::ColorRGBW, 3> prusa);

/// M150 : une couleur ou une animation du G-code, jusqu'au prochain changement d'état ; la barre la montre telle quelle
inline std::atomic<bool> from_gcode = false;

/// Cette étape d'une opération du filament n'attend personne et la barre la montre : pas d'orange pour un changement d'outil
bool shows(PhasesLoadUnload phase);

/// L'imprimante attend quelqu'un : une question ou une erreur d'une opération du filament (phase, sans opération : nullopt),
/// ou le MMU qui ne répond pas, comme le bandeau d'état jaune ou rouge. Clignote aussi hors impression, où Prusa n'allume rien
bool waits(std::optional<PhasesLoadUnload> phase);

} // namespace od3d::led_bar
