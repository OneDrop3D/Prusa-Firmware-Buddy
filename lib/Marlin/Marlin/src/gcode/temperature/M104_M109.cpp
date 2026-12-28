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

#include "../../inc/MarlinConfigPre.h"

#include "M104_M109.hpp"

#include "../gcode.h"
#include "../../module/temperature.h"
#include "../../module/motion.h"
#include "../../module/planner.h"
#include "../../lcd/ultralcd.h"
#include <utils/variant_utils.hpp>
#include <option/has_loadcell.h>
#include <option/has_mmu2.h>
#if HAS_LOADCELL() && HAS_MMU2()
  #include <feature/od3d/pa_od3d.hpp> // OneDrop3D (F4) : buse gardée chaude après la mesure automatique du PA
#endif
#include <feature/od3d/preset_priority_od3d.hpp> // OneDrop3D (17/12) : préréglage prioritaire sur le fichier
#if HAS_MMU2()
  #include <feature/od3d/filament_memory_od3d.hpp> // OneDrop3D (28/12) : chauffe du départ
  #include <feature/od3d/hand_temps_od3d.hpp>
#endif
#include "../../Marlin.h"

#if ENABLED(PRINTJOB_TIMER_AUTOSTART)
  #include "../../module/printcounter.h"
#endif

#if ENABLED(SINGLENOZZLE)
  #include "../../module/tool_change.h"
#endif

#include "marlin_server.hpp"

/** \addtogroup G-Codes
 * @{
 */

/**
 *### M104: Set hot end temperature <a href="https://reprap.org/wiki/G-code#M104:_Set_Extruder_Temperature">M104: Set Extruder Temperature</a>
 *
 *#### Usage
 *
 *    M104 [ S | D | T ]
 *
 * #### Parameters
 *
 * - `S` - Set temperature
 * - `D` - Display temperature (otherwise actual temp will be displayed)
 * - `T` - Tool
 */
void GcodeSuite::M104() {

  if (DEBUGGING(DRYRUN)) return;

  const std::optional<PhysicalToolIndex> tool = stdext::get_optional<PhysicalToolIndex>(get_target_physical_from_command());
  if (!tool.has_value()) return;

  if (parser.seenval('S')) {
    int16_t temp = od3d::preset_priority::nozzle_for_print(static_cast<int16_t>(parser.value_celsius())); // OneDrop3D
    #if HAS_LOADCELL() && HAS_MMU2()
      temp = od3d::pa::start_nozzle_target(temp);
    #endif
    #if HAS_MMU2()
      temp = od3d::filament_memory::start_heat(temp).target; // OneDrop3D (28/12) : autre filament à sortir d'abord
    #endif
    #if ENABLED(SINGLENOZZLE)
      singlenozzle_temp[tool->to_raw()] = temp;
      if (!stdext::holds_value(PhysicalToolIndex::currently_selected(), *tool)) return;
    #endif
    thermalManager.setTargetHotend(temp, *tool);
  }

  if(parser.seenval('D')) {
    // Override display_temp set by setTargetHotend
    // This is a legit use
    marlin_server::call_manually::set_temp_to_display( parser.value_celsius(), *tool);
  }
}

/**
 *### M109: Set hot end temperature and wait <a href="https://reprap.org/wiki/G-code#M109:_Set_Extruder_Temperature_and_Wait">M109: Set Extruder Temperature and Wait</a>
 *
 *#### Usage
 *
 *    M109 [ S | R | C | D | F | T ]
 *
 * #### Parameters
 *
 * - `S` - Wait for extruder(s) to reach temperature. Waits only when heating.
 * - `R` - Wait for extruder(s) to reach temperature. Waits when heating and cooling.
 * - `C` - Wait until the hotend reaches this temperature without changing the target.
 *         Waits only when heating, at most as long as a regular target wait.
 * - `D` - Display temperature (otherwise actual temp will be displayed)
 * - `F` - Autotemp flag.
 * - `T` - Tool
 */
void GcodeSuite::M109() {
  const std::optional<PhysicalToolIndex> tool = stdext::get_optional<PhysicalToolIndex>(get_target_physical_from_command());
  if (!tool.has_value()) return;
  M109Flags flags {
    .target_temp = static_cast<int16_t>(
      parser.seenval('S') ? od3d::preset_priority::nozzle_for_print(static_cast<int16_t>(parser.value_celsius())) : // OneDrop3D (pas R : le palpage)
      parser.seenval('R') ? parser.value_celsius() : 0
    ),
    .wait_heat = parser.seenval('S'),
    .wait_heat_or_cool = parser.seenval('R'),
    .autotemp = parser.boolval('F'),
    .display_temp = parser.seenval('D') ? std::optional<float>(parser.value_celsius()) : std::nullopt,
    .early_return_temperature = parser.seenval('C') ? std::optional<float>(parser.value_celsius()) : std::nullopt,
  };
  #if HAS_MMU2()
    if (flags.wait_heat_or_cool && queue.od3d_from_file()) {
      flags.target_temp = od3d::hand_temps::probe_for_print(flags.target_temp); // OneDrop3D (28/12) : palpage, choisi à la main
    }
    // OneDrop3D (28/12) : avant le premier T, buse vide ou autre filament à sortir : c'est lui qui attend la température
    if (flags.wait_heat && !DEBUGGING(DRYRUN)) {
      if (const auto start = od3d::filament_memory::start_heat(flags.target_temp); !start.wait) {
        thermalManager.setTargetHotend(start.target, *tool);
        return;
      }
    }
  #endif
  M109_no_parser(*tool, flags);
}

void M109_no_parser(PhysicalToolIndex tool, const M109Flags& flags) {

  if (DEBUGGING(DRYRUN)) return;

  const bool no_wait_for_cooling = flags.wait_heat && !flags.wait_heat_or_cool;
  const bool set_temp = no_wait_for_cooling || flags.wait_heat_or_cool;
  if (set_temp) {
    int16_t temp = flags.target_temp;
    #if HAS_LOADCELL() && HAS_MMU2()
      temp = od3d::pa::start_nozzle_target(temp);
    #endif
    #if ENABLED(SINGLENOZZLE)
      singlenozzle_temp[tool.to_raw()] = temp;
      if (!stdext::holds_value(PhysicalToolIndex::currently_selected(), tool)) return;
    #endif
    thermalManager.setTargetHotend(temp, tool);
    if(flags.display_temp.has_value()) {
      // Override display_temp set by setTargetHotend
      // This is a legit use
      marlin_server::call_manually::set_temp_to_display(*flags.display_temp, tool);
    }
  }

  if (set_temp || flags.early_return_temperature.has_value()) {
    (void)thermalManager.wait_for_hotend(tool, { .no_wait_for_cooling = no_wait_for_cooling, .fan_cooling = flags.autotemp, .early_return_temperature = flags.early_return_temperature });
  }
  #if HAS_LOADCELL() && HAS_MMU2()
    od3d::pa::release_start_hold(); // OneDrop3D (N-01) : filament remis seulement à la fin de l'attente qui suit la levée du verrou
  #endif

  return;
}
/** @}*/
