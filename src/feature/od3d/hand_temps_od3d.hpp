/// @file
/// OneDrop3D (19/12) : températures d'impression et de ramming de chaque bobine, choisies à la main pendant une impression à
/// plusieurs bobines (Paramètres › « Températures des bobines »). Elles passent devant le fichier et les préréglages jusqu'à
/// la fin de l'impression, pause et coupure de courant comprises (règles : hand_temps_math_od3d.hpp). Fichier d'une seule
/// bobine : rien ici, il ne remet pas la température après la première couche.
#pragma once

#include "hand_temps_math_od3d.hpp"

#include <module/temperature.h>
#include <tool_index.hpp>

namespace od3d::hand_temps {

/// Plus bas, la buse peut passer sous EXTRUDE_MINTEMP pendant le ramming ou la purge : Marlin n'extruderait plus
inline constexpr int16_t min_celsius = EXTRUDE_MINTEMP + 10;

// ---- Interface (toute tâche) ----

/// Valeur en vigueur d'un outil du fichier, choisie à la main ou vue dans le fichier ; 0 : pas encore connue (impression :
/// celle de preset_priority::file_nozzle())
int16_t get(Kind kind, uint8_t tool);

/// 0 : celle du fichier. La bobine en place change tout de suite, les autres et le ramming à leur tour
void set(Kind kind, uint8_t tool, int16_t celsius);

// ---- Thread de Marlin ----

void on_print_start();

/// M104 S ou M109 S du fichier ; base : la consigne préréglages compris ; used : les outils du fichier
int16_t for_print(int16_t requested, int16_t base, std::span<const Demand> used);

/// T, avant le chargement : la bobine qui arrive a sa température
void on_tool_change(VirtualToolIndex slot);

/// Buse réglée à l'écran pendant l'impression : la bobine en place garde cette température
void by_hand(int16_t celsius);

/// À chaque tour de cycle()
void step();

State save();
void restore(const State &state);

} // namespace od3d::hand_temps
