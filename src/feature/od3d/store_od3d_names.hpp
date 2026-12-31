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
inline constexpr uint16_t led_bar = journal::hash("OD3D Bar Colours"); ///< (« OD3D LED Bar » : même empreinte que « User Filament Parameters » de Prusa)
inline constexpr uint16_t animations = journal::hash("OD3D Animations"); ///< 25/12
inline constexpr uint16_t part_cooling = journal::hash("OD3D Part Cooling"); ///< 25/12
inline constexpr uint16_t alert_25_g = journal::hash("OD3D Alert 25 g"); ///< 26/12
inline constexpr uint16_t nozzle_e3d = journal::hash("OD3D Nozzle E3D"); ///< 26/12
inline constexpr uint16_t update = journal::hash("OD3D Update");
inline constexpr uint16_t update_tried = journal::hash("OD3D Update Tried");
inline constexpr uint16_t plate = journal::hash("OD3D Plate");
inline constexpr uint16_t plate_temps = journal::hash("OD3D Plate Temps");
inline constexpr uint16_t preset_priority = journal::hash("OD3D Preset Priority");
inline constexpr uint16_t priority_by_hand = journal::hash("OD3D Priority By Hand"); ///< 20/12
inline constexpr uint16_t transition = journal::hash("OD3D Transition"); ///< retiré (T135) : DeprecatedStore
inline constexpr uint16_t speed_limits = journal::hash("OD3D Speed Limits"); ///< T228
inline constexpr uint16_t wiper = journal::hash("OD3D Nozzle Wiper"); ///< T226
inline constexpr uint16_t plate_z = journal::hash("OD3D Plate Z"); ///< 27/12
inline constexpr uint16_t brush_shift = journal::hash("OD3D Brush Shift"); ///< 27/12
inline constexpr uint16_t purge_bin = journal::hash("OD3D Purge Bin"); ///< 27/12
inline constexpr uint16_t vents = journal::hash("OD3D Vent Lever"); ///< 30/12 (« OD3D Vents » : même empreinte que « User Filament Parameters 3 »)
inline constexpr uint16_t wall_speeds = journal::hash("OD3D Wall Speeds"); ///< 31/12
inline constexpr uint16_t wall_avoid = journal::hash("OD3D Wall Avoid"); ///< 31/12
inline constexpr uint16_t ptfe_before = journal::hash("OD3D PTFE Before"); ///< audit du 22/12
// Mode stylo (doc/od3d/STYLO.md)
inline constexpr uint16_t stylo_monte = journal::hash("OD3D Stylo Present");
inline constexpr uint16_t stylo_xy = journal::hash("OD3D Stylo XY");
inline constexpr uint16_t stylo_calage = journal::hash("OD3D Stylo Calage");
inline constexpr uint16_t stylo_seuil = journal::hash("OD3D Stylo Seuil");
inline constexpr uint16_t porte_stylo = journal::hash("OD3D Porte Stylo");
inline constexpr uint16_t porte_stylo_3d = journal::hash("OD3D Porte Stylo 3D"); ///< B1 (13/12) : impressions 3D permises
inline constexpr uint16_t stylo_vis = journal::hash("OD3D Stylo Vis"); ///< T179 (13/12) : vis du stylo montée
inline constexpr uint16_t shaper_holder = journal::hash("OD3D Shaper Holder"); ///< 19/12
// Relecture R3 : nouveau nom, le test du doigt mémorisé avant (seuil pris avant le bruit) est oublié une fois
inline constexpr uint16_t stylo_doigt = journal::hash("OD3D Stylo Doigt 2");
inline constexpr uint16_t stylo_pression = journal::hash("OD3D Stylo Pression");
inline constexpr uint16_t stylo_depasse = journal::hash("OD3D Stylo Depasse");
inline constexpr uint16_t stylo_poche = journal::hash("OD3D Stylo Point Poche"); ///< T183 (13/12) : point suivant dans la poche (« OD3D Stylo Poche » : même empreinte que « Side FS Ref Value 6 » de Prusa)

} // namespace od3d::store::names
