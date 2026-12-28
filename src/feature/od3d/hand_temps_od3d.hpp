/// @file
/// OneDrop3D (19/12, 28/12) : températures choisies à la main pendant une impression : chaque bobine (impression, ramming), le
/// plateau et le palpage (Paramètres › « Températures », ou l'aperçu des températures). Elles passent devant le fichier et les
/// préréglages jusqu'à la fin de l'impression, pause et coupure de courant comprises (règles : hand_temps_math_od3d.hpp).
#pragma once

#include "hand_temps_math_od3d.hpp"

#include <tool_index.hpp>

namespace od3d::hand_temps {

// ---- Interface (toute tâche) ----

/// Valeur en vigueur d'un outil du fichier, choisie à la main ou vue dans le fichier ; 0 : pas encore connue (impression :
/// celle de preset_priority::file_nozzle())
int16_t get(Kind kind, uint8_t tool);

/// 0 : celle du fichier. La bobine en place change tout de suite, les autres et le ramming à leur tour
void set(Kind kind, uint8_t tool, int16_t celsius);

int16_t get(Shared which);
/// 0 : celle du fichier. Le plateau change tout de suite
void set(Shared which, int16_t celsius);

/// Température d'impression notée, pas encore posée : la buse finit de palper d'abord ; 0 : aucune
int16_t planned();

// ---- Thread de Marlin ----

void on_print_start();

/// M104 S ou M109 S du fichier ; base : la consigne préréglages compris ; used : les outils du fichier
int16_t for_print(int16_t requested, int16_t base, std::span<const Demand> used);

/// T, avant le chargement : la bobine qui arrive a sa température
void on_tool_change(VirtualToolIndex slot);

/// Buse réglée à l'écran pendant l'impression : la bobine en place garde cette température. Ni en pause (la reprise remet
/// celle d'avant, comme Prusa), ni du ramming au T (ce n'est plus la température d'impression). Vrai : seulement notée, le
/// départ palpe encore le plateau (elle coulerait sur la plaque) ou attend le premier T
bool by_hand(int16_t celsius);

/// Plateau réglé à l'écran
void bed_by_hand(int16_t celsius);

/// M140 et M190 du fichier, préréglage et plateau froid compris ; M109 R du fichier avant la première couche
int16_t bed_for_print(int16_t target);
int16_t probe_for_print(int16_t target);

/// À chaque tour de cycle()
void step();

State save();
void restore(const State &state);

} // namespace od3d::hand_temps
