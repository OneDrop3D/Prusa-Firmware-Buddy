/// @file
#include "spool_assign_od3d.hpp"

#include "filament_memory_od3d.hpp"
#include "spool_join_od3d.hpp"
#include "spool_usage_od3d.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <feature/prusa/MMU2/mmu2_mk4.h>
#include <feature/tool_mapping/tool_mapping_preset.hpp>
#include <filament.hpp>
#include <gcode_info.hpp>
#include <logging/log.hpp>
#include <module/prusa/spool_join.hpp>
#include <module/prusa/tool_mapper.hpp>
#include <tool_index.hpp>
#include <tools_mapping.hpp>

LOG_COMPONENT_REF(MMU2);

namespace od3d::spool_assign {

static_assert(slots == VirtualToolIndex::count && slots == GcodeToolIndex::count);
static_assert(sizeof(Spool::material) == filament_name_buffer_size);

Order current_order() {
    Order order;
    for (const auto tool : GcodeToolIndex::all()) {
        order[tool.to_raw()] = tools_mapping::to_physical_tool(tool.to_raw());
    }
    return order;
}

void set_order(const Order &order) {
    ToolMapper::GcodeToVirtualArray mapping = ToolMapper::empty_mapping;
    for (const auto tool : GcodeToolIndex::all()) {
        if (const uint8_t slot = order[tool.to_raw()]; slot < slots) {
            mapping[tool] = VirtualToolIndex::from_raw(slot);
        }
    }
    tool_mapper = mapping;
}

Spool read_spool(uint8_t slot) {
    Spool spool;
    if (const FilamentType type = FilamentType::for_tool(VirtualToolIndex::from_raw(slot))) {
        const FilamentTypeParameters params = type.parameters();
        strlcpy(spool.material.data(), params.name.data(), spool.material.size());
        if (params.color.has_value()) {
            spool.family = family_of(*params.color);
        }
    }
    if (const auto usage = spool_usage::report(slot)) {
        spool.left_g = int16_t(std::clamp<long>(std::lround(usage->remaining_g), 0, INT16_MAX));
    }
    return spool;
}

Spools read_spools() {
    Spools spools;
    for (uint8_t s = 0; s < slots; ++s) {
        spools[s] = read_spool(s);
    }
    return spools;
}

Order slots_for(const Tools &tools, bool single_tool) {
    Order direct = slicer_order;
    if (!MMU2::mmu2.Enabled()) {
        return direct;
    }
    if (single_tool) {
        // Échangé avec l'outil de cet emplacement : chaque outil garde un emplacement
        std::swap(direct[0], direct[filament_memory::single_tool_slot(tools[0].material)]);
    }
    const ToolMappingPreset preset = default_tool_mapping_preset();
    if (preset == ToolMappingPreset::direct || preset == ToolMappingPreset::empty) {
        return direct;
    }
    return assign(tools, read_spools(), direct, filament_memory::loaded_slot().value_or(slots));
}

void apply() {
    const GCodeInfo &info = GCodeInfo::getInstance();
    if (!MMU2::mmu2.Enabled() || info.is_od3d_stylo()) {
        return;
    }
    if (!tool_mapper.is_enabled()) {
        spool_join.reset(); // relais restés d'une impression sans association (« Réimprimer »)
        Tools tools;
        for (const auto tool : GcodeToolIndex::all()) {
            const GCodeInfo::ExtruderInfo &extruder = info.get_extruder_info(tool);
            if (extruder.used()) {
                const uint8_t g = tool.to_raw();
                tools[g] = { .material = extruder.filament_name.data(), .need_g = need(extruder.filament_used_g.value_or(0)), .family = file_family(g, extruder.extruder_colour) };
            }
        }
        // L'ordre du trancheur reste « sans association », comme avant : l'écran d'association de Prusa, s'il s'ouvre sur
        // un écart, propose alors son propre choix
        if (const Order order = slots_for(tools, info.is_singletool_gcode()); order != slicer_order) {
            set_order(order);
            log_info(MMU2, "Spools for T0-T4: %u %u %u %u %u", order[0] + 1u, order[1] + 1u, order[2] + 1u, order[3] + 1u, order[4] + 1u);
        }
    }
    apply_persistent_spool_joins();
}

} // namespace od3d::spool_assign
