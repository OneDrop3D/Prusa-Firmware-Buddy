/// @file
/// OneDrop3D (08/12) : nos réglages hors de l'EEPROM. Le config_store de Prusa (EEPROM de 8 Ko, deux banques, 75 % au
/// plus : 2 550 octets) était plein ; nos éléments passent dans un second journal de Prusa (journal::Backend : mêmes
/// classes, mêmes noms, mêmes identifiants, transactions protégées par un CRC) posé sur un fichier de la LittleFS de la
/// flash externe (/system, 8 Mo).
/// - Accès : od3d_store().od3d_xxx.get() / set(), comme config_store().
/// - Démarrage : init() juste après filesystem_init() (main.cpp), avant les tâches de l'interface et de Marlin. Avant,
///   les éléments ont leur valeur par défaut, ou celle reprise de l'EEPROM au premier démarrage. Aucun set() avant init().
/// - Premier démarrage après la mise à jour : migrate_from_eeprom(), une migration du config_store (migrations.hpp, dans
///   init_config_store()), copie nos valeurs de l'EEPROM dans la RAM ; init() les écrit ensuite dans le fichier.
/// - Restent dans l'EEPROM : le poids des bobines et le filament chargé, écrits pendant l'impression (store_definition.hpp).
#pragma once

#include <config_store/store_definition.hpp>
#include <feature/od3d/plate_od3d.hpp>
#include <feature/od3d/purge_bin_math_od3d.hpp>
#include <feature/od3d/wall_speed_od3d.hpp>
#include <feature/od3d/preset_priority_math_od3d.hpp>
#include <journal/store.hpp>
#include "store_od3d_names.hpp"
#include <feature/factory_reset/factory_reset.hpp>
#include <common/visit_all_struct_fields.hpp>
#include <common/aggregate_arity.hpp>
#include <option/has_od3d_stylo.h>
#include <feature/od3d/stylo_math_od3d.hpp>
#include <feature/od3d/pen_holder_math_od3d.hpp>
#include <feature/od3d/vents_od3d.hpp>
#include <feature/od3d/wiper_math_od3d.hpp>

namespace od3d::store {

using namespace config_store_ns; // ItemFlag, AnyDefaultConstructor… : les éléments gardent leur texte du config_store

/// Le fichier du journal : deux banques de 2 Ko (l'une reste valable pendant que l'autre s'écrit), un bloc de la W25X
inline constexpr const char *path = "/system/od3d_reglages.bin";
inline constexpr uint16_t file_size = 4096;

journal::Backend &backend();

struct CurrentStore : public journal::CurrentStoreConfig<journal::Backend, backend> {
#if HAS_NOZZLE_THERMAL_COMPENSATION()
    /// OneDrop3D (F2) : compensation de la dilatation de la buse, désactivable
    StoreItem<bool, true, ItemFlag::features, journal::hash("OD3D Nozzle Thermal Compensation")> od3d_nozzle_thermal_compensation;
    /// OneDrop3D (M2003) : pente de la dilatation mesurée [nm/°C] par buse réglée (indice :
    /// buddy::nozzle_thermal_compensation::nozzle_key()) ; 0 : jamais mesurée, modèle de Prusa
    StoreItemArray<uint16_t, uint16_t(0), ItemFlag::calibrations, journal::hash("OD3D Nozzle Expansion"), 8, 8> od3d_nozzle_expansion;
#endif
    /// 26/12 : buse E3D montée (Matériel › Tête) ; une mesure faite avec une buse Prusa ne sert pas à elle, ni l'inverse
    StoreItem<bool, false, ItemFlag::hw_config, names::nozzle_e3d> od3d_nozzle_e3d;

#if HAS_SPOOL_JOIN() && HAS_MMU2() // IF-24 : INDX, relais de Prusa seulement (spool_join_od3d.cpp : MMU)
    /// OneDrop3D (F3) : relais de bobine permanents, « emplacement n vide → emplacement k » (0xff : aucun)
    StoreItem<bool, true, ItemFlag::features, journal::hash("OD3D Spool Join")> od3d_spool_join;
    StoreItemArray<uint8_t, uint8_t(0xff), ItemFlag::features, journal::hash("OD3D Spool Join Target"), 16, VirtualToolIndex::count> od3d_spool_join_target;
#endif
#if ENABLED(OD3D_SKEW_CORRECTION_XY) // IF-24 : pas sur l'INDX (M1988 de Prusa)
    /// OneDrop3D (F15) : facteur d'équerrage XY (M852 I), 0 = aucune correction ; appliqué au démarrage
    StoreItem<float, 0.0f, ItemFlag::calibrations, journal::hash("OD3D Skew XY")> od3d_skew_xy;
#endif
    /// OneDrop3D (F18) : musique des moteurs. Fichier .mid choisi (nom court 8.3, à la racine de la clé), moteurs
    /// (0 : X et Y, 1 : X seul, 2 : Z) et lecture à la fin de chaque impression réussie (coupée par défaut)
    StoreItem<std::array<char, 13>, std::array<char, 13> {}, ItemFlag::features, journal::hash("OD3D Music File")> od3d_music_file;
    StoreItem<uint8_t, 0, ItemFlag::features, journal::hash("OD3D Music Motors")> od3d_music_motors;
    StoreItem<bool, false, ItemFlag::features, journal::hash("OD3D Music At Print End")> od3d_music_at_print_end;
#if HAS_MMU2()
    /// OneDrop3D (F4) : pressure advance mesuré par emplacement (k_none : à mesurer), effacé au changement de bobine.
    StoreItemArray<od3d::pa::Record, AnyDefaultConstructor {}, ItemFlag::calibrations, journal::hash("OD3D PA Slot"), 8, VirtualToolIndex::count> od3d_pa;
    /// OneDrop3D (F4) : « le PA de l'imprimante prime » sur le M572 du trancheur (actif par défaut, X-04 : le K mesuré sert
    /// dès qu'il est valable pour la buse et la matière)
    StoreItem<bool, true, ItemFlag::features, journal::hash("OD3D PA Printer Wins")> od3d_pa_printer_wins;
    /// OneDrop3D (F4) : « PA automatique » (od3d::pa::AutoMode : 0 désactivé, 1 à la 1re impression d'une bobine ; 2,
    /// l'ancien « à chaque impression », est lu comme 1)
    StoreItem<uint8_t, 0, ItemFlag::features, journal::hash("OD3D PA Auto")> od3d_pa_auto;
    /// OneDrop3D (F4-b) : « Grand motif PA » en un clic (repères, choix à l'œil) ; false (par défaut) : motif compact
    StoreItem<bool, false, ItemFlag::features, journal::hash("OD3D PA Large")> od3d_pa_large;
    /// OneDrop3D (F44) : maillage du plateau gardé (points majeurs, conditions et date du palpage) et « Réutiliser le
    /// maillage » : âge maximal en heures, 0 = désactivé. CORE One seulement : OD3D_MESH_MEMORY() de
    /// mesh_memory_od3d.hpp (le Record garde la grille 7 × 7 ; celle de la CORE One L est en 9 × 9)
    #if PRINTER_IS_PRUSA_COREONE()
    StoreItem<od3d::mesh_memory::Record, od3d::mesh_memory::Record {}, ItemFlag::calibrations, journal::hash("OD3D Bed Mesh")> od3d_mesh;
    StoreItem<uint8_t, 0, ItemFlag::features, journal::hash("OD3D Bed Mesh Reuse Hours")> od3d_mesh_reuse_hours;
    #endif
    /// OneDrop3D (F6) : température minimale mesurée par emplacement, effacés au changement de bobine.
    StoreItemArray<od3d::calib::Record, AnyDefaultConstructor {}, ItemFlag::calibrations, journal::hash("OD3D Spool Calib"), 8, VirtualToolIndex::count> od3d_spool_calib;
    /// OneDrop3D (M2000) : saut de vitesse de l'extrudeur gardé par emplacement (marge comprise), effacé au changement
    /// de bobine ; accélération max du filament = saut / K
    StoreItemArray<od3d::e_jump::Record, AnyDefaultConstructor {}, ItemFlag::calibrations, journal::hash("OD3D E Jump"), 8, VirtualToolIndex::count> od3d_e_jump;
#endif
#if ENABLED(OD3D_MPCTEMP) // IF-24 : pas sur l'INDX (modèle thermique de Prusa)
    /// OneDrop3D (F7) : régulation de la buse, false = PID de Prusa (par défaut), true = MPC (seulement avec une
    /// calibration valable) ; paramètres du modèle MPC (M306 T ou M306 P C R A F H), non valables tant que non calibrés
    StoreItem<bool, false, ItemFlag::features | ItemFlag::common_misconfigurations, journal::hash("OD3D MPC Enabled")> od3d_mpc_enabled; // REGL-25 : expérimental
    StoreItem<od3d::mpc::Params, od3d::mpc::Params {}, ItemFlag::calibrations, journal::hash("OD3D MPC Model")> od3d_mpc_params;
#endif
    /// OneDrop3D (F29) : recettes du climat de la chambre par matière (chamber_climate_math_od3d.hpp : bit n plafond,
    /// bit n + moitié descente douce ; préréglages par PresetFilamentType, filaments de l'utilisateur par indice),
    /// toutes coupées par défaut ; paliers de la descente douce du plateau (°C, minutes, seuil °C)
    StoreItem<uint32_t, 0, ItemFlag::features, journal::hash("OD3D Climate Preset Recipes")> od3d_climate_preset_recipes;
    StoreItem<uint16_t, 0, ItemFlag::features, journal::hash("OD3D Climate User Recipes")> od3d_climate_user_recipes;
    StoreItem<uint8_t, 5, ItemFlag::features, journal::hash("OD3D Soft Cooldown Step")> od3d_cooldown_step;
    StoreItem<uint8_t, 5, ItemFlag::features, journal::hash("OD3D Cooldown Interval")> od3d_cooldown_interval;
    StoreItem<uint8_t, 50, ItemFlag::features, journal::hash("OD3D Cooldown Floor")> od3d_cooldown_floor;
    /// OneDrop3D (25/12) : impression finie, plateau à 90 °C au plus : les ventilateurs de l'enceinte refroidissent la pièce jusqu'à 45 °C
    StoreItem<bool, true, ItemFlag::features, names::part_cooling> od3d_part_cooling;
    /// OneDrop3D (UI-13) : températures des préréglages de Prusa modifiées par l'utilisateur, indice = PresetFilamentType
    /// (filament_presets_math_od3d.hpp : -1 = valeur de Prusa) ; lues par FilamentType::parameters() seulement
    StoreItemArray<od3d::filament_presets::Override, AnyDefaultConstructor {}, ItemFlag::user_presets, journal::hash("OD3D Preset Overrides"), 32, std::to_underlying(PresetFilamentType::_count_sparse)> od3d_preset_overrides;
    /// OneDrop3D (17/12) : préréglages prioritaires sur le fichier (preset_priority_math_od3d.hpp : un mot par paramètre, bit n =
    /// PresetFilamentType n). Aucun au départ : une valeur modifiée avant cette version laisse le fichier décider
    StoreItem<od3d::preset_priority::Masks, od3d::preset_priority::Masks {}, ItemFlag::user_presets, names::preset_priority> od3d_preset_priority;
    /// 20/12 : les cases de la buse et du plateau, cochées d'office avec la valeur jusque-là, ont été décochées une fois
    StoreItem<bool, false, ItemFlag::user_presets, names::priority_by_hand> od3d_priority_by_hand;
#if HAS_MMU2()
    /// 26/12 : l'alerte de fin de bobine, enregistrée à 50 g d'office avec chaque bobine, est passée une fois à 25 g
    StoreItem<bool, false, ItemFlag::printer_state, names::alert_25_g> od3d_alert_25_g;
#endif
    /// OneDrop3D (T226) : essuyeur de buse : sorte, place relevée, couches entre deux nettoyages
    StoreItem<od3d::wiper::Saved, od3d::wiper::Saved {}, ItemFlag::features, names::wiper> od3d_wiper;
    /// OneDrop3D (27/12) : décalage de la brosse de Prusa, relevé par l'assistant
    StoreItem<od3d::wiper::BrushShift, od3d::wiper::BrushShift {}, ItemFlag::features, names::brush_shift> od3d_brush_shift;
    /// OneDrop3D (27/12) : bac de purge devant le plateau : posé, place en X, recul du filament
    StoreItem<od3d::purge_bin::Saved, od3d::purge_bin::Saved {}, ItemFlag::features, names::purge_bin> od3d_purge_bin;
    /// OneDrop3D (30/12) : levier des aérations ailleurs que celui de Prusa
    StoreItem<od3d::vents::Place, od3d::vents::Place {}, ItemFlag::hw_config, names::vents> od3d_vents;
    /// OneDrop3D (F30) : reprise sans cicatrice (coupée par défaut) ; petite purge dans le remplissage et rétraction,
    /// en dixièmes de mm (la purge était en mm jusqu'au 25/11 : une ancienne valeur vaut 10 fois moins, toujours sûre)
    StoreItem<bool, false, ItemFlag::features, journal::hash("OD3D Clean Resume Enabled")> od3d_clean_resume;
    StoreItem<uint8_t, 10, ItemFlag::features, journal::hash("OD3D Clean Resume Purge")> od3d_clean_resume_purge;
    StoreItem<uint8_t, 8, ItemFlag::features, journal::hash("OD3D Clean Resume Retract")> od3d_clean_resume_retract;
#if ENABLED(OD3D_MPCTEMP)
    /// OneDrop3D (F8) : température selon le débit, seulement avec le MPC (coupée par défaut) ; seuil [mm³/s] et
    /// hausse maximale [°C]
    StoreItem<bool, false, ItemFlag::features, journal::hash("OD3D Flow Temp Enabled")> od3d_flow_temp_enabled;
    StoreItem<uint8_t, od3d::mpc::default_flow_threshold, ItemFlag::features, journal::hash("OD3D Flow Temp Threshold")> od3d_flow_temp_threshold;
    StoreItem<uint8_t, od3d::mpc::default_flow_max_boost, ItemFlag::features, journal::hash("OD3D Flow Temp Max Boost")> od3d_flow_temp_max_boost;
#endif
    /// OneDrop3D (F26) : avance du ventilateur pièce [dixièmes de seconde], 0 (par défaut) = comme Prusa
    StoreItem<uint8_t, 0, ItemFlag::features, journal::hash("OD3D Fan Lead")> od3d_fan_lead;
    /// OneDrop3D (08/12) : attentes de stabilisation coupées (od3d::heat_soak::Off : plateau `G29 G` et M190, buse
    /// M109), 0 (par défaut) = comme Prusa
    StoreItem<uint8_t, 0, ItemFlag::features, journal::hash("OD3D Heat Soak Off")> od3d_heat_soak_off;
    /// OneDrop3D (08/12) : plateau posé (od3d::plate::Id, 0 = d'origine) et températures du lit des plateaux froids
    /// (od3d::plate::Temps, pour PLA et PETG)
    StoreItem<uint8_t, 0, ItemFlag::user_presets, names::plate> od3d_plate;
    StoreItem<od3d::plate::Temps, od3d::plate::Temps {}, ItemFlag::user_presets, names::plate_temps> od3d_plate_temps;
    StoreItem<od3d::plate::Heights, od3d::plate::Heights {}, ItemFlag::user_presets, names::plate_z> od3d_plate_z;
#if HAS_LOADCELL() && HAS_MMU2() // IF-24 : collision_od3d.cpp ; jamais sur l'INDX (IC-10)
    /// OneDrop3D (F38) : sécurité collision par la cellule de charge (coupée par défaut) ; sensibilité (0 faible,
    /// 1 normale, 2 élevée) ; action (0 mettre en pause, 1 prévenir seulement)
    StoreItem<bool, false, ItemFlag::features, journal::hash("OD3D Collision Enabled")> od3d_collision_enabled;
    StoreItem<uint8_t, 1, ItemFlag::features, journal::hash("OD3D Collision Sensitivity")> od3d_collision_sensitivity;
    StoreItem<uint8_t, 0, ItemFlag::features, journal::hash("OD3D Collision Action")> od3d_collision_action;
#endif
    /// OneDrop3D (F39) : mode veille (od3d::sleep::Settings : actif, délai, écran, lumières, chauffes et leur délai,
    /// moteurs, ventilateurs), à la place de l'atténuation des lumières de Prusa
    StoreItem<od3d::sleep::Settings, od3d::sleep::Settings {}, ItemFlag::user_interface, journal::hash("OD3D Sleep Settings")> od3d_sleep;
    /// OneDrop3D (F39) : maintien du moteur Z en veille [% du courant de maintien], 0 = Z coupé (od3d::sleep::z_hold_levels)
    StoreItem<uint8_t, od3d::sleep::default_z_hold, ItemFlag::user_interface, journal::hash("OD3D Sleep Z Hold")> od3d_sleep_z_hold;
    /// OneDrop3D : thème de l'interface G (od3d::theme::Id, Réglages › Interface › Thème), 0 = Classique
    StoreItem<uint8_t, 0, ItemFlag::user_interface, journal::hash("OD3D Theme")> od3d_theme;
    /// OneDrop3D : sons de l'interface (od3d::ui_sounds : bits 0-1 le niveau, bit 2 le clic au toucher)
    StoreItem<uint8_t, 1, ItemFlag::user_interface, names::ui_sounds> od3d_ui_sounds;
    /// OneDrop3D (T96) : au repos, les LED de couleur (barre d'état, bandeau sous le plateau) prennent la couleur du thème
    StoreItem<bool, false, ItemFlag::user_interface, names::theme_leds> od3d_theme_leds;
    /// OneDrop3D (17/12) : la barre LED montre le filament, la chauffe et l'impression en couleur (od3d::led_bar) ; false :
    /// comme Prusa
    StoreItem<bool, true, ItemFlag::user_interface, names::led_bar> od3d_led_bar;
    /// OneDrop3D (25/12) : animations de l'interface (od3d::motion, Réglages › Écran) ; false : tout est posé d'un coup
    StoreItem<bool, true, ItemFlag::user_interface, names::animations> od3d_animations;
    /// OneDrop3D (19/12) : mise à jour automatique (bit 0 : active, bit 1 : versions bêta) ; numéro de la dernière version
    /// installée ou tentée (od3d::update) : jamais deux fois seule
    StoreItem<uint8_t, 1, ItemFlag::features, names::update> od3d_update;
    StoreItem<uint32_t, uint32_t(0), ItemFlag::features, names::update_tried> od3d_update_tried;
    /// OneDrop3D (31/12) : vitesses que la paroi visible évite (od3d::wall_speed), mesurées par M1993 ; et le réglage
    StoreItem<od3d::wall_speed::List, od3d::wall_speed::List {}, ItemFlag::calibrations, names::wall_speeds> od3d_wall_speeds;
    StoreItem<bool, true, ItemFlag::features, names::wall_avoid> od3d_wall_avoid;
#if HAS_MANUAL_BELT_TUNING() && HAS_INPUT_SHAPER_CALIBRATION() // IF-24 : là où l'assistant est compilé (INDX compris : série « Accéléromètre »)
    /// OneDrop3D (assistant de calibration) : par calibration du registre (indice = od3d::calib_registry::Test), dernière
    /// version menée à bien, dernier résultat et sa date ; « Accéléromètre disponible »
    StoreItemArray<od3d::calib_registry::Record, AnyDefaultConstructor {}, ItemFlag::calibrations, journal::hash("OD3D Calib Done"), 16, od3d::calib_registry::base_tests> od3d_calib_done;
    StoreItem<od3d::calib_registry::Accelerometer, od3d::calib_registry::Accelerometer::unknown, ItemFlag::features, journal::hash("OD3D Accelerometer")> od3d_accelerometer;
#endif
    /// OneDrop3D (assistant de calibration, bilan chiffré) : chiffres du dernier succès de chaque test (indice = Test),
    /// le « avant » de la fois suivante (od3d::calib_registry::Values)
    StoreItemArray<od3d::calib_registry::Values, AnyDefaultConstructor {}, ItemFlag::calibrations, journal::hash("OD3D Calib Values"), 16, od3d::calib_registry::base_tests> od3d_calib_values;
#if HAS_MMU2()
    /// OneDrop3D (N4) : vitesse de la poulie du MMU mesurée par M2002 et durée d'un cycle avant / après
    /// (od3d::mmu_speed::Saved), renvoyée au MMU à chaque démarrage
    StoreItem<od3d::mmu_speed::Saved, od3d::mmu_speed::Saved {}, ItemFlag::calibrations, journal::hash("OD3D MMU Speeds")> od3d_mmu_speeds;
    /// Longueur du tube du MMU avant sa mesure en cours [mm], 0 : aucune à remettre (ptfe_od3d.cpp ; audit du 22/12, n° 89)
    StoreItem<uint16_t, 0, ItemFlag::calibrations, names::ptfe_before> od3d_ptfe_before;
    /// OneDrop3D (F10) : pointe du filament par emplacement (od3d::tip::Stats), écrite à la fin de chaque impression
    StoreItemArray<od3d::tip::Stats, AnyDefaultConstructor {}, ItemFlag::stats, journal::hash("OD3D Tip Stats"), 8, VirtualToolIndex::count> od3d_tip_stats;
#endif
#if HAS_OD3D_STYLO()
    /// OneDrop3D (T228) : limites de vitesse (od3d::speed_limits::Level), 0 = comme Prusa
    StoreItem<uint8_t, 0, ItemFlag::features | ItemFlag::common_misconfigurations, names::speed_limits> od3d_speed_limits; // REGL-25
    /// OneDrop3D : mode stylo (doc/od3d/STYLO.md). Un stylo est peut-être monté : origine refusée, pas de reprise après
    /// une coupure, « Retirez le stylo » au démarrage ; buse du dernier calage X/Y validé [centièmes de mm, {0, 0} :
    /// jamais]
    StoreItem<bool, false, ItemFlag::printer_state, names::stylo_monte> od3d_stylo_monte;
    StoreItem<std::array<int16_t, 2>, std::array<int16_t, 2> {}, ItemFlag::calibrations, names::stylo_xy> od3d_stylo_xy;
    /// Force qui compte comme un contact [g]
    StoreItem<uint8_t, od3d::stylo_math::seuil_defaut_g, ItemFlag::features, names::stylo_seuil> od3d_stylo_seuil_g;
    /// Porte-stylo monté (F1c) : mis à Oui au premier travail au stylo ; porte fermée, ni origine ni départ d'impression
    StoreItem<bool, false, ItemFlag::printer_state, names::porte_stylo> od3d_porte_stylo;
    /// 19/12 : l'input shaper de l'autre montage de la tête (avec ou sans porte-stylo) ; celui qui sert est dans le config_store
    StoreItem<od3d::pen_holder::Shaper, od3d::pen_holder::Shaper {}, ItemFlag::calibrations, names::shaper_holder> od3d_shaper_holder;
    /// B1 (13/12) : « Impressions 3D avec le porte-stylo » (Réglages › Impression). Oui : une impression 3D part avec le
    /// porte-stylo monté, sans stylo (T175) ; Non : refusée (STY-10). Oui au départ : la pièce de l'utilisateur ne touche
    /// plus à droite pendant l'origine ; le réglage reste pour la couper si une pièce touche
    StoreItem<bool, true, ItemFlag::features, names::porte_stylo_3d> od3d_porte_stylo_3d;
    /// T179 (13/12) : vis du stylo montée (tête Ø 19, 32 mm : elle touche la vitre quand la tête est devant ; le porte-stylo
    /// seul ne touche pas). Oui dès qu'un stylo est monté ; Non quand l'utilisateur confirme l'avoir retirée. Oui au départ,
    /// le sens sûr : avec le porte-stylo déclaré monté, la première impression 3D demande une fois de retirer la vis
    StoreItem<bool, true, ItemFlag::printer_state, names::stylo_vis> od3d_stylo_vis;
    /// Test du doigt réussi une fois : le capteur sent le stylo (§4 du plan du 11/12) ; pression visée au calage Z [g]
    StoreItem<bool, false, ItemFlag::calibrations, names::stylo_doigt> od3d_stylo_doigt;
    StoreItem<uint8_t, od3d::stylo_math::pression_defaut_g, ItemFlag::features, names::stylo_pression> od3d_stylo_pression_g;
    /// Dépassement du dernier calage réussi [centièmes de mm], 0 : aucun ; sans lui, pas de calage Z par le capteur (§5)
    StoreItem<uint16_t, 0, ItemFlag::calibrations, names::stylo_depasse> od3d_stylo_depasse;
    /// T183 (13/12) : le point de la poche du prochain calage de la hauteur (stylo_math::point_poche), un de plus à chaque
    /// calage : un feutre ne marque plus toujours le même endroit
    StoreItem<uint8_t, 0, ItemFlag::calibrations, names::stylo_poche> od3d_stylo_poche;
#endif
};

/// Éléments retirés : leur identifiant reste réservé (pas de collision). Un ancien enregistrement est ignoré au chargement
/// (Store::load_item ne trouve aucun élément), sans message, et disparaît à la prochaine réécriture d'une banque
struct DeprecatedStore : public journal::DeprecatedStoreConfig<journal::Backend> {
    /// Changement de page « éclair » (T110, 10/12), retiré le 11/12 (T135 : balayage de haut en bas, plus d'extinction)
    StoreItem<uint8_t, 0, names::transition> od3d_transition;
#if HAS_MMU2()
    /// « Limiter au débit mesuré » (F5), retiré le 19/12 avec la mesure du débit maximal
    StoreItem<bool, false, journal::hash("OD3D Flow Limit")> od3d_flow_limit;
#endif
#if HAS_OD3D_STYLO()
    /// Calage du stylo choisi (0 capteur, 1 à la main, 2 gravité), retiré le 13/12 (T170) : chaque travail part du capteur
    StoreItem<uint8_t, 0, names::stylo_calage> od3d_stylo_calage;
#endif
};

inline constexpr std::span<const journal::Backend::MigrationFunction> no_migrations {};
using Store = journal::Store<CurrentStore, DeprecatedStore, no_migrations>;

Store &journal_store();

namespace detail {
    /// f(id) pour chaque identifiant enregistré : un par élément, un par case des tableaux
    constexpr void for_each_id(auto &&f) {
        CurrentStore s {};
        visit_all_struct_fields(s, [&](auto &item) {
            using Item = std::remove_cvref_t<decltype(item)>;
            if constexpr (requires { Item::hashed_id_first; }) {
                for (uint16_t id = Item::hashed_id_first; id <= Item::hashed_id_last; ++id) {
                    f(id);
                }
            } else {
                f(Item::hashed_id);
            }
        });
    }
    consteval size_t id_count() {
        size_t n = 0;
        for_each_id([&](uint16_t) { ++n; });
        return n;
    }
} // namespace detail

/// Identifiants de nos éléments : la migration du config_store les cherche dans l'EEPROM
inline constexpr auto ids = [] {
    std::array<uint16_t, detail::id_count()> ids {};
    size_t n = 0;
    detail::for_each_id([&](uint16_t id) { ids[n++] = id; });
    return ids;
}();

/// Place prise dans une banque (même calcul que le contrôle du config_store) ; une banque = la moitié du fichier
inline constexpr size_t used_bytes = sizeof(CurrentStore) + aggregate_arity<CurrentStore>() * sizeof(journal::Backend::ItemHeader);
inline constexpr size_t limit_bytes = (file_size / 2 / 100) * 75;
static_assert(used_bytes < limit_bytes, "réglages OneDrop3D : la banque du fichier est presque pleine, agrandir file_size");

/// Migration du config_store (pendant init_config_store(), avant les constructeurs C++) : nos valeurs de l'EEPROM,
/// dans la RAM seulement
void migrate_from_eeprom(journal::Backend &eeprom);

/// Après filesystem_init() : charge le fichier ; l'écrit s'il est neuf ou abîmé, ou après une migration
void init();

/// Réinitialisation d'usine de Prusa sans « effacement complet » (celui-ci efface déjà toute la flash externe) : le
/// fichier est refait avec les seuls éléments que l'utilisateur garde
void factory_reset(FactoryReset::ItemBitset items_to_keep);

} // namespace od3d::store

/// Nos réglages (fichier de la flash externe) : od3d_store().od3d_xxx.get() / set()
od3d::store::CurrentStore &od3d_store();
