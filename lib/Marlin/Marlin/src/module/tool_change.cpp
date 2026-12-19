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

#include "../inc/MarlinConfigPre.h"

#include "tool_change.h"
#include <utils/overloaded_visitor.hpp>
#include <mapi/motion.hpp>

#include <option/has_toolchanger.h>
#if HAS_TOOLCHANGER()
  #include <module/prusa/toolchanger.h>
  #include <option/has_pause.h>
  #if HAS_PAUSE()
    #include <feature/od3d/clean_resume_od3d.hpp> // OneDrop3D (F30)
  #endif
#endif

#include <option/has_mmu2.h>
#if HAS_MMU2()
  #include <feature/prusa/MMU2/mmu2_mk4.h>
  #include <feature/od3d/hand_temps_od3d.hpp> // OneDrop3D (19/12)
  #include <option/has_loadcell.h>
  #if HAS_LOADCELL()
    #include <feature/od3d/pa_od3d.hpp> // OneDrop3D (F4)
  #endif
#endif

#if EXTRUDERS > 1
  toolchange_settings_t toolchange_settings;  // Initialized by settings.load()
#endif

#if ENABLED(SINGLENOZZLE)
  uint16_t singlenozzle_temp[EXTRUDERS];
  uint8_t singlenozzle_fan_speed[EXTRUDERS];
#endif

#if HAS_LEVELING
  #include "../feature/bedlevel/bedlevel.h"
#endif

/**
 * Perform a tool-change, which may result in moving the
 * previous tool out of the way and the new tool into place.
 * Returns true on success, false if the toolchanger reported a failure.
 */
bool tool_change(const std::variant<VirtualToolIndex, PhysicalToolIndex, NoTool> new_tool,
                 [[maybe_unused]] tool_return_t return_type /*= tool_return_t::to_current*/,
                 [[maybe_unused]] tool_change_lift_t z_lift /*= tool_change_lift_t::full_lift*/,
                 [[maybe_unused]] bool z_return /*= true*/){

  #if HAS_MMU2()
    if (const auto *slot = std::get_if<VirtualToolIndex>(&new_tool)) {
      od3d::hand_temps::on_tool_change(*slot); // OneDrop3D (19/12) : température choisie à la main, avant le chargement
    }
    match(new_tool,
      [](VirtualToolIndex virtual_tool){ MMU2::mmu2.tool_change(virtual_tool.to_raw()); },
      [](PhysicalToolIndex physical_tool){ /* do nothing */ static_assert(PhysicalToolIndex::count == 1); },
      [](NoTool){ MMU2::mmu2.unload(); }
    );
    #if HAS_LOADCELL()
      od3d::pa::on_tool_change(); // OneDrop3D (F4) : PA mesuré de l'emplacement, si le réglage est actif
    #endif
    return true;

  #elif HAS_TOOLCHANGER()
    using MaybePhysical = std::variant<PhysicalToolIndex, NoTool>;
    auto maybe_physical = match(new_tool,
      [](VirtualToolIndex virtual_tool) -> MaybePhysical { return virtual_tool.to_physical(); },
      [](PhysicalToolIndex physical_tool) -> MaybePhysical { return physical_tool; },
      [](NoTool) -> MaybePhysical { return NoTool{}; }
    );
    const auto before = PhysicalToolIndex::currently_selected_opt();
    const bool changed = prusa_toolchanger.tool_change(maybe_physical, return_type, current_position.xyz(), z_lift, z_return);
    #if HAS_PAUSE()
      if (PhysicalToolIndex::currently_selected_opt() != before) {
        od3d::clean_resume::on_tool_change(); // OneDrop3D (F30) : la reprise ne trace pas sur le remplissage d'une autre tête
      }
    #endif
    return changed;

  #else
    #error Not implemented
  #endif
}
