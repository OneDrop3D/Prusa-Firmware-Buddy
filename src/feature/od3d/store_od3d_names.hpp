/// @file
/// OneDrop3D : identifiants des éléments nés dans le fichier de réglages (od3d_store), jamais dans l'EEPROM.
/// Le générateur des empreintes du journal (utils/persistent_stores/journal_hashes_generator.py) lit ce fichier en
/// plus de store_definition.hpp (src/persistent_stores/CMakeLists.txt) : un nom absent des deux ne compile pas
/// (« Unknown hash »), un nom écrit dans les deux est refusé (doublon). Les éléments venus de l'EEPROM gardent leur nom
/// dans store_definition.hpp (DeprecatedStore) ; un nouvel élément d'od3d_store a son nom ici, et seulement ici.
#pragma once

#include <journal/store_config.hpp>

#include <cstdint>

namespace od3d::store::names {

inline constexpr uint16_t ui_sounds = journal::hash("OD3D UI Sounds");
inline constexpr uint16_t theme_leds = journal::hash("OD3D Theme LEDs");
inline constexpr uint16_t plate = journal::hash("OD3D Plate");
inline constexpr uint16_t plate_temps = journal::hash("OD3D Plate Temps");
inline constexpr uint16_t transition = journal::hash("OD3D Transition");

} // namespace od3d::store::names
