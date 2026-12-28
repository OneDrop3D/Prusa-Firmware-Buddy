/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2019 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
 *
 * Based on Sprinter and grbl.
 * Copyright (c) 2011 Camiel Gubbels / Erik van der Zalm
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "../../inc/MarlinConfig.h"

#if HAS_HEATED_BED

#include "../gcode.h"
#include "../queue.h"
#include "../../module/temperature.h"
#include "../../module/motion.h"
#include "../../lcd/ultralcd.h"

#if ENABLED(PRINTJOB_TIMER_AUTOSTART)
  #include "../../module/printcounter.h"
#endif

#include "../../Marlin.h" // for wait_for_heatup and idle()
#include <marlin_server.hpp>
#include <option/has_mmu2.h>
#if HAS_MMU2()
  #include <feature/od3d/hand_temps_od3d.hpp> // OneDrop3D (28/12)
#endif
#include <feature/od3d/plate_od3d.hpp> // OneDrop3D (08/12) : plateau froid posé
#include <feature/od3d/preset_priority_od3d.hpp> // OneDrop3D (17/12) : préréglage prioritaire sur le fichier

/** \addtogroup G-Codes
 * @{
 */

/// OneDrop3D (08/12) : pendant une impression, la consigne du fichier devient celle du préréglage prioritaire, puis celle du
/// plateau froid posé (jamais plus haute). Une commande envoyée à la main (console, Connect) passe telle quelle, même pendant
/// l'impression (SECU-5) ; imprimé par l'USB, rien ne vient d'un fichier : toutes comptent
static int16_t bed_target_od3d(int16_t requested) {
  const bool from_print = marlin_server::is_printing() && (queue.od3d_from_file() || marlin_server::od3d_print_is_serial());
  if (!from_print) {
    return requested;
  }
  const int16_t target = od3d::plate::for_print(od3d::preset_priority::bed_for_print(requested));
  #if HAS_MMU2()
    return od3d::hand_temps::bed_for_print(target); // OneDrop3D (28/12) : choisi à la main, il reste
  #else
    return target;
  #endif
}

/**
 *### M140: Set bed temperature <a href="https://reprap.org/wiki/G-code#M140:_Set_Bed_Temperature_.28Fast.29">M140: Set Bed Temperature (Fast)</a>
 *
 *#### Usage
 *
 *    M140 [ S ]
 *
 * #### Parameters
 *
 * - `S` - Set target bed temperature
 */
void GcodeSuite::M140() {
  if (DEBUGGING(DRYRUN)) return;
  if (parser.seenval('S')) thermalManager.setTargetBed(bed_target_od3d(static_cast<int16_t>(parser.value_celsius())));
}

/**
 *### M190: Wait for bed current temp to reach target temp <a href="https://reprap.org/wiki/G-code#M190:_Wait_for_bed_temperature_to_reach_target_temp">M190: Wait for bed temperature to reach target temp</a>
 *
 *#### Usage
 *
 *    M190 [ S | R ]
 *
 *#### Parameters
 *
 * - `S` - Set target bed temperature and waits only when heating
 * - `R` - Set target bed temperature and waits when heating and/or cooling
 */
void GcodeSuite::M190() {
  if (DEBUGGING(DRYRUN)) return;

  const bool no_wait_for_cooling = parser.seenval('S');
  if (no_wait_for_cooling || parser.seenval('R')) {
    thermalManager.setTargetBed(bed_target_od3d(static_cast<int16_t>(parser.value_celsius())));
    #if ENABLED(PRINTJOB_TIMER_AUTOSTART)
      if (parser.value_celsius() > BED_MINTEMP)
        print_job_timer.start();
    #endif
  }
  else return;

  thermalManager.wait_for_bed(no_wait_for_cooling);
}

/** @}*/

#endif // HAS_HEATED_BED
