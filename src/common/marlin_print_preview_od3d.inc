// OneDrop3D : recopié tel quel dans marlin_print_preview.cpp, après les #include, par son #include, à la même place
// (socle-5, T133 : déplacement pur, sans changement de code).
#include <feature/od3d/print_start_od3d.hpp>
#if HAS_MMU2()
    #include <feature/od3d/spool_assign_od3d.hpp>
#endif

namespace {
/// OneDrop3D : ce départ vient de « Imprimer maintenant » (print_start_od3d.hpp), lu au début de l'aperçu
bool od3d_auto_unload = false;

#if HAS_MMU2()
/// OneDrop3D : emplacement où l'impression commence quand le G-code n'utilise qu'un outil (association des outils
/// comprise) ; nullopt s'il en utilise plusieurs ou si son outil n'est associé à aucun emplacement
std::optional<uint8_t> od3d_only_slot() {
    std::optional<uint8_t> slot;
    for (auto gcode_tool : GcodeToolIndex::all()) {
        if (!GCodeInfo::getInstance().get_extruder_info(gcode_tool).used()) {
            continue;
        }
        const auto virtual_tool = stdext::get_optional<VirtualToolIndex>(gcode_tool.to_virtual());
        if (slot || !virtual_tool) {
            return std::nullopt;
        }
        slot = virtual_tool->to_raw();
    }
    return slot;
}
#endif
} // namespace
