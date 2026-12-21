/**
 * @file
 */
#pragma once
#include "../../lib/Marlin/Marlin/src/gcode/parser.h"
#include "../../lib/Marlin/Marlin/src/gcode/gcode.h"

#include <option/has_gantry_squareness_check.h>
#include <option/has_heaters_selftest_gcode.h>
#include <option/has_htcontroller.h>
#include <option/has_selftest.h>
#include <option/has_esp.h>
#include <option/has_toolchanger.h>
#include <option/has_tool_mapping.h>
#include <option/has_side_leds.h>
#include <option/has_manual_belt_tuning.h>
#include <option/has_i2c_expander.h>
#include <option/has_chamber_api.h>
#include <option/has_nozzle_cleaner.h>
#include <option/has_nozzle_cleaner_lite.h>
#include <option/has_emergency_stop.h>
#include <option/buddy_enable_connect.h>
#include <option/has_door_sensor_calibration.h>
#include <option/has_chamber_vents.h>
#include <option/has_spool_join.h>
#include <option/has_indx.h>
#include <option/has_wastebin_counter.h>
#include <option/has_tool_offset_sensor.h>

#include <gcode/gcode_parser.hpp>

/// the version of the g-code that the printer supports
#define GCODE_LEVEL 2

/**
 * @brief Prusa specific gcode suite
 */
namespace PrusaGcodeSuite {

GcodeSuite::VirtualToolFromCommand get_target_virtual_from_command(const GCodeParser2 &p);
GcodeSuite::VirtualToolFromCommand get_target_virtual_from_command_p(const GCodeParser2 &p);
GcodeSuite::PhysicalToolFromCommand get_target_physical_from_command(const GCodeParser2 &p);
GcodeSuite::PhysicalToolFromCommand get_target_physical_from_command_p(const GCodeParser2 &p);
/** \defgroup G-Codes G-Code Commands
 * @{
 */

#if HAS_NOZZLE_CLEANER() || HAS_NOZZLE_CLEANER_LITE()
void G12(); ///< Nozzle Cleaning
#endif
void G26(); //< first layer calibration
void G162(); //< calibrate Z
void G163(); //< measure length of axis
void G123(); //< Manual move

void M0();

void M104_1(); //< Set hotend temperature with preheat & stealth mode support

void M123(); //< Fan speed reporting

#if HAS_CHAMBER_API()
void M141(); ///< Set chamber temperature
#endif

#if HAS_CHAMBER_FILTRATION_API()
void M147_148(); //< Enable/disable filtration
#endif

void M150();

#if HAS_SIDE_LEDS()
void M151();
#endif

#if HAS_CHAMBER_API()
void M191(); ///< Wait for chamber temperature
#endif

#if HAS_I2C_EXPANDER()
void M262(); //< IO Expander: Configure pin
void M263(); //< IO Expander: Read selected pin
void M264(); //< IO Expander: Set up selected pin
void M265(); //< IO Expander: Toggle selected output pin
void M267(); //< IO Expander: Set register
void M268(); //< IO Expander: Read register
#endif // HAS_I2C_EXPANDER()

void M300(); //< Beep
void M505() = delete; //< set eeprom variable

/// @name MMU G-CODES
/// @{
void M704(); //< Load filament to MMU
void M1704(); //< Load test
void M705(); //< Eject filament from MMU
void M706(); //< Cut filament by MMU
void M707(); //< Read variable from MMU
void M708(); //< Write variable to MMU
void M709(); //< MMU turn on/off/reset
/// @}

#if HAS_TOOL_OFFSET_SENSOR()
void G427(); ///< Tool offset calibration (Z-probe + XY tool offset board calib)
void M1985(); //< INDX tool offsets calibration
#endif

#if HAS_NOZZLE_CLEANER()
void G750(); ///< Move to absolute X,Y position with nozzle cleaner origin offset
#endif

#ifdef PRINT_CHECKING_Q_CMDS
/// @name Print checking commands
///
/// ## Common parameters
///
/// - `Q` - get machine value
///       - query is done during gcode execution (printing)
/// - `P` - check if supplied value matches machine value
///       - This check is done before starting the print from file
///       - This parameter is ignored during print or if supplied via USB CDC
/// @{
void M862_1(); //< Check nozzle diameter
void M862_2(); //< Check model code
void M862_3(); //< Check model name
void M862_4(); //< Check firmware version
void M862_5(); //< Check gcode level
void M862_6(); //< Check gcode level
/// @}
#endif

#if HAS_TOOL_MAPPING()
void M863(); //< tool mapping control
#endif

#if HAS_SPOOL_JOIN()
void M864(); //< spool join control
#endif

void M865(); //< Set up ad-hoc filament

#if HAS_CHAMBER_VENTS()
void M870(); ///< Open or close ventilation intake
#endif

void M591(); //< configure Filament stuck monitoring
#if PRINTER_IS_PRUSA_iX()
void M853(); //< Align z motors over bed pins/end of axis
#endif
#if HAS_MANUAL_BELT_TUNING()
void M961(); //< Manual Belt tuning
#endif

void M997(); //< Update firmware. Prusa STM32 platform specific
void M999();

#if BUDDY_ENABLE_CONNECT()
void M1200(); //< Set ready for printing (Connect-related)
#endif // BUDDY_ENABLE_CONNECT()

void M1600(); //< Menu change filament. Prusa STM32 platform specific
void M1601(); //< Filament stuck detected, Prusa STM32 platform specific

void M1700(); //< Preheat. Prusa STM32 platform specific
void M1701(); //< Autoload. Prusa STM32 platform specific
void M1702(); //< Coldpull. Prusa platform specific
#if HAS_ESP()
void M1703(); //< Wi-fi setup. Prusa platform specific
#endif

#if HAS_AUTO_RETRACT()
void M1705(); //< Autoretract
#endif

void M1978(); //< Fan Selftest
#if HAS_DOOR_SENSOR_CALIBRATION()
void M1980(); //< Door sensor calibration
#endif
#if HAS_SELFTEST()
void M1981(); //< Filament sensors selftest
#endif
#if HAS_INDX()
void M1982(); //< INDX dock calibration
void M1983(); //< INDX nozzle cleaner calibration
void M1984(); //< Manually park a stuck nozzle into a dock
#endif
#if HAS_GANTRY_SQUARENESS_CHECK()
void M1988(); //< Gantry squareness wizard (S = silent measurement)
#endif
#if HAS_WASTEBIN_COUNTER()
void M1986(); //< Empty the wastebin / reset its counter
#endif
#if HAS_HEATERS_SELFTEST_GCODE()
void M1987(); //< Heater selftest
#endif
#if HAS_HTCONTROLLER() && HAS_SELFTEST()
void M1989(); //< Chamber heater selftest
#endif

void M1990(); //< OneDrop3D : déplacer X ou Y sans origine, arrêt au contact
void M852(); //< OneDrop3D (F15) : correction d'équerrage XY
void M1991(); //< OneDrop3D : musique des moteurs (fichier .mid de la clé)
void M1993(); //< OneDrop3D (F22) : carte des vitesses critiques (accéléromètre)
void M1997(); //< OneDrop3D (F33) : amortissement réel des axes X et Y (accéléromètre)
void M1989(); //< OneDrop3D : assistant de calibration (préparation, vérification, série d'étapes)
void M1994(); //< OneDrop3D (F4) : mesure du pressure advance d'un emplacement (cellule de charge)
void M1998(); //< OneDrop3D (F29) : descente douce du plateau (démarrer, arrêter, état)
void M1999(); //< OneDrop3D (F41) : tube PTFE avant du MMU mesuré
void M2002(); //< OneDrop3D (N4) : vitesse de la poulie du MMU mesurée
void M2007(); //< OneDrop3D (T188) : test de frottement du MMU
void M1996(); //< OneDrop3D (F6) : température minimale d'un emplacement (cellule de charge)
void M2001(); //< OneDrop3D (N3) : temps de montée du ventilateur pièce, règle l'avance de F26
void M2003(); //< OneDrop3D : dilatation de la buse mesurée (cellule de charge), par buse
void M2000(); //< OneDrop3D : saut de vitesse de l'extrudeur d'un emplacement, accélération max du filament (cellule de charge)
void M2010(); //< OneDrop3D (lot UI-0) : mesure de l'écran ajoutée à /usb/OD3D_UI.CSV
void M2011(); //< OneDrop3D (F30) : type de tracé (remplissage ou non), rendu par la lecture du fichier
void refuse_od3d(const char *message); //< OneDrop3D (M2020, M2030) : message (texte N_) jusqu'à une réponse, comme M0, puis arrêt de l'impression
void M2020(); //< OneDrop3D : entrée en mode stylo (doc/od3d/STYLO.md)
void M2021(); //< OneDrop3D : mode stylo, stylo i sur n
void M2022(); //< OneDrop3D : mode stylo, fin du tracé
void M2030(); //< OneDrop3D (T213) : départ rapide, de la première chauffe à l'attente avant la purge
void M2031(); //< OneDrop3D (T226) : essuyeur de buse
void M2032(); //< OneDrop3D (T234) : origine X/Y vérifiée, mode Soigné
void M2004(); //< OneDrop3D : accélération max utile de X et Y (accéléromètre), proposée pour M201
void M2005(); //< OneDrop3D : pose de l'accéléromètre (inclinaison, axes, fixation)
void M2006(); //< OneDrop3D : vérification de l'input shaper (vibrations avec et sans filtre)
void M306(); //< OneDrop3D (F7) : régulation MPC de la buse, calibration (T), mode (M), paramètres
void M9140(); //< Set normal (non-stealth) mode
void M9141(); //< Get stealth mode status
void M9150(); //< Set stealth mode

void M9200(); //< Re-load IS settings from config store
void M9201(); //< Reset to default motion parameters (accelerations, feedrates, ...)

#if HAS_PRECISE_HOMING_COREXY()
void M9202(); //< Clear precise homing calibration
#endif

void M9933(); //< Cork for tracking when gcode finished executing

#if HAS_CRASH_DETECTION()
void M9944(); ///< Execute G-Code interrupt
#endif

#if EXTRUDERS > 1
void M9934(); ///< Multi filament change
#endif

#if HAS_TOOLCHANGER()
void P0(); //< Tool park
#endif

/** @}*/

} // namespace PrusaGcodeSuite
