/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2020 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 */

#include "../gcode.h"
#include "../../module/motion.h"
#include <option/has_crash_detection.h>

#if ENABLED(NANODLP_Z_SYNC)
  // #error dead code found by automatic analyses (see BFW-5461)
  #include "../../module/planner.h"
#endif

#if HAS_CRASH_DETECTION()
  #include <feature/prusa/crash_recovery.hpp>
#endif

#include <option/has_nozzle_cleaner_lite.h>
#if HAS_NOZZLE_CLEANER_LITE()
  #include <feature/od3d/wiper_od3d.hpp> // OneDrop3D (T226)
#endif

#include <feature/od3d/purge_bin_od3d.hpp> // OneDrop3D (27/12)
#include <option/has_cancel_object.h>
#if HAS_CANCEL_OBJECT()
  #include <feature/cancel_object/cancel_object.hpp>
  #include <feature/od3d/object_map_od3d.hpp> // OneDrop3D : plan du plateau de « Annuler des objets »
#endif

#include <option/has_pause.h>
#if HAS_PAUSE()
  #include <feature/od3d/clean_resume_od3d.hpp> // OneDrop3D (F30)
#endif

#include <option/has_mmu2.h>
#if HAS_MMU2()
  #include <algorithm>
  #include <feature/od3d/filament_memory_od3d.hpp> // OneDrop3D (F43)
#endif

extern xyze_pos_t destination;

#if ENABLED(VARIABLE_G0_FEEDRATE)
  // #error dead code found by automatic analyses (see BFW-5461)
  feedRate_t fast_move_feedrate = MMM_TO_MMS(G0_FEEDRATE);
#endif

/** \addtogroup G-Codes
 * @{
 */

/**
 *### G0, G1: Coordinated movement of X Y Z E axes <a href="https://reprap.org/wiki/G-code#G0_.26_G1:_Move">G0 & G1: Move</a>
 *
 *#### Usage
 *
 *    G0 [ X | Y | Z | E | F ]
 *    G1 [ X | Y | Z | E | F ]
 *
 *#### Parameters
 *
 *  - `X` - The position to move to on the X axis
 *  - `Y` - The position to move to on the Y axis
 *  - `Z` - The position to move to on the Z axis
 *  - `E` - The amount to extrude between the starting point and ending point
 *  - `F` - The feedrate per minute of the move between the starting point and ending point (if supplied)
 */
void GcodeSuite::G0_G1(TERN_(HAS_FAST_MOVES, const bool fast_move/*=false*/)) {
  TERN_(FULL_REPORT_TO_HOST_FEATURE, set_and_report_grblstate(M_RUNNING));

  #if HAS_CRASH_DETECTION()
    // allow full instruction recovery
    crash_s.set_gcode_replay_flags(Crash_s::RECOVER_FULL);
  #endif

  #ifdef G0_FEEDRATE
    // #error dead code found by automatic analyses (see BFW-5461)
    feedRate_t old_feedrate;
    #if ENABLED(VARIABLE_G0_FEEDRATE)
      // #error dead code found by automatic analyses (see BFW-5461)
      if (fast_move) {
        old_feedrate = feedrate_mm_s;             // Back up the (old) motion mode feedrate
        feedrate_mm_s = fast_move_feedrate;       // Get G0 feedrate from last usage
      }
    #endif
  #endif

  get_destination_from_command();                 // Get X Y [Z[I[J[K]]]] [E] F (and set cutter power)

  #if HAS_CANCEL_OBJECT()
    // !!! MUST BE after get_destination_from_command
    // get_destination_from_command can also change the feedrate, effect of which we should keep
    if (buddy::cancel_object().is_current_object_cancelled()) {
      return;
    }
  #endif

  #if OD3D_PURGE_BIN()
    if (od3d::purge_bin::take_move()) { // OneDrop3D (27/12) : la purge du départ, versée dans le bac
      return;
    }
  #endif

  #ifdef G0_FEEDRATE
    // #error dead code found by automatic analyses (see BFW-5461)
    if (fast_move) {
      #if ENABLED(VARIABLE_G0_FEEDRATE)
        // #error dead code found by automatic analyses (see BFW-5461)
        fast_move_feedrate = feedrate_mm_s;       // Save feedrate for the next G0
      #else
        // #error dead code found by automatic analyses (see BFW-5461)
        old_feedrate = feedrate_mm_s;             // Back up the (new) motion mode feedrate
        feedrate_mm_s = MMM_TO_MMS(G0_FEEDRATE);  // Get the fixed G0 feedrate
      #endif
    }
  #endif

  #if HAS_PAUSE()
    // OneDrop3D (F30) : tracés de remplissage gardés pour la reprise sans cicatrice (rien si l'option est coupée)
    od3d::clean_resume::on_print_move(current_position.x, current_position.y, current_position.z, current_position.e,
      destination.x, destination.y, destination.z, destination.e);
  #endif

  #if HAS_NOZZLE_CLEANER_LITE()
    // OneDrop3D (T226) : couches et place de la pièce, pour nettoyer la buse toutes les N couches
    od3d::wiper::on_print_move(current_position.x, current_position.y, current_position.e, destination.x, destination.y, destination.z, destination.e);
  #endif

  #if HAS_CANCEL_OBJECT()
    // OneDrop3D : place de l'objet en cours sur le plan du plateau ; ses extrusions seulement (ni trajets ni essuyages)
    if (destination.e > current_position.e) {
      od3d::object_map::on_extrusion(current_position.x, current_position.y, destination.x, destination.y);
    }
  #endif

  #if ANY(POLAR)
    #error Dead code
  #else
    #if HAS_MMU2()
      // OneDrop3D (F43, retour du 26/11) : filament gardé au départ, la purge du MMU ramenée à celle sans MMU. Le tracé
      // extrude sa part, puis finit sans extruder, à la vitesse d'un déplacement ; avant elle, « load to the nozzle » remet
      // exactement le recul du T (PURGE-12). E relatif seulement (M83 de PrusaSlicer)
      const bool xy = destination.x != current_position.x || destination.y != current_position.y;
      const float asked = destination.e - current_position.e;
      if (asked > 0) {
        od3d::filament_memory::start_heat_release(); // OneDrop3D (28/12) : pas de T avant ce tracé, la température que M109 n'a pas attendue
        od3d::filament_memory::start_heat_wait();
      }
      const float given = axis_is_relative(E_AXIS)
        ? od3d::filament_memory::start_purge_e(xy, !xy && destination.z == current_position.z && parser.seenval('E'), asked, destination.y)
        : asked;
      if (!xy && given != asked) {
        destination.e = current_position.e + given;
      }
      if (xy && given < asked) {
        const float part = given / asked;
        if (part > 0.f) {
          xyze_pos_t mid = destination;
          mid.x = current_position.x + (destination.x - current_position.x) * part;
          mid.y = current_position.y + (destination.y - current_position.y) * part;
          mid.z = current_position.z + (destination.z - current_position.z) * part;
          mid.e = current_position.e + (destination.e - current_position.e) * part;
          prepare_move_to(mid, feedrate_mm_s, { .move = { .is_printing_move = true } });
        }
        destination.e = current_position.e; // la suite du tracé, sans extruder
        prepare_move_to(destination, std::max<feedRate_t>(feedrate_mm_s, MMM_TO_MMS(8000)), { .move = { .is_printing_move = true } });
      } else
    #endif
    prepare_move_to(destination, feedrate_mm_s, { .move = { .is_printing_move = true } });
  #endif

  #ifdef G0_FEEDRATE
    // #error dead code found by automatic analyses (see BFW-5461)
    // Restore the motion mode feedrate
    if (fast_move) feedrate_mm_s = old_feedrate;
  #endif

  #if ENABLED(NANODLP_Z_SYNC)
    // #error dead code found by automatic analyses (see BFW-5461)
    #if ENABLED(NANODLP_ALL_AXIS)
      // #error dead code found by automatic analyses (see BFW-5461)
      #define _MOVE_SYNC parser.seenval('X') || parser.seenval('Y') || parser.seenval('Z')  // For any move wait and output sync message
    #else
      // #error dead code found by automatic analyses (see BFW-5461)
      #define _MOVE_SYNC parser.seenval('Z')  // Only for Z move
    #endif
    if (_MOVE_SYNC) {
      planner.synchronize();
      SERIAL_ECHOLNPGM(STR_Z_MOVE_COMP);
    }
    TERN_(FULL_REPORT_TO_HOST_FEATURE, set_and_report_grblstate(M_IDLE));
  #else
    TERN_(FULL_REPORT_TO_HOST_FEATURE, report_current_grblstate_moving());
  #endif
}

/** @}*/
