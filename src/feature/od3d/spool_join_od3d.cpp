/// @file
#include "spool_join_od3d.hpp"
#include "spool_join_math_od3d.hpp"

#include <config_store/store_instance.hpp>
#include <cstring>
#include <filament.hpp>
#include <gcode_info.hpp>
#include <logging/log.hpp>
#include <module/prusa/spool_join.hpp>
#include <module/prusa/tool_mapper.hpp>
#include <option/has_filament_tracker.h>
#include <option/has_mmu2.h>
#include <tools_mapping.hpp>
#include <feature/od3d/store_od3d.hpp>
#if HAS_FILAMENT_TRACKER()
    #include <feature/od3d/spool_usage_od3d.hpp>
#endif

LOG_COMPONENT_REF(MMU2);

namespace od3d {

namespace {

    using namespace spool_join_math;
    static_assert(slots == VirtualToolIndex::count && slots == GcodeToolIndex::count);

    /// Emplacements employés par le fichier de l'impression, un bit chacun
    uint8_t used_by_print() {
        Links mapping;
        uint8_t tools = 0;
        for (const auto tool : GcodeToolIndex::all()) {
            mapping[tool.to_raw()] = tools_mapping::to_physical_tool(tool.to_raw()); // no_tool : pas associé
            tools |= uint8_t(GCodeInfo::getInstance().get_extruder_info(tool).used() << tool.to_raw());
        }
        return used_slots(mapping, tools);
    }

    /// Bobine finie, d'après le suivi du poids : elle ne relaie personne
    bool is_empty([[maybe_unused]] uint8_t slot) {
#if HAS_FILAMENT_TRACKER()
        const auto usage = spool_usage::report(slot);
        return usage && usage->remaining_g < 1;
#else
        return false;
#endif
    }

    /// Même matière et même couleur, les deux couleurs connues
    bool same_spool(uint8_t a, uint8_t b) {
        const FilamentType ta = FilamentType::for_tool(VirtualToolIndex::from_raw(a)), tb = FilamentType::for_tool(VirtualToolIndex::from_raw(b));
        if (!ta || !tb) {
            return false;
        }
        const FilamentTypeParameters pa = ta.parameters(), pb = tb.parameters();
        return strcmp(pa.name.data(), pb.name.data()) == 0 && pa.color.has_value() && pb.color.has_value() && *pa.color == *pb.color;
    }

    /// Même matière, les deux connues (une règle manuelle peut changer de couleur, jamais de matière)
    bool same_material(VirtualToolIndex a, VirtualToolIndex b) {
        const FilamentType ta = FilamentType::for_tool(a), tb = FilamentType::for_tool(b);
        return ta && tb && strcmp(ta.parameters().name.data(), tb.parameters().name.data()) == 0;
    }

    void apply_automatic_joins(uint8_t used) {
        Links before;
        uint8_t unusable = 0;
        for (const auto slot : VirtualToolIndex::all()) {
            const uint8_t s = slot.to_raw();
            const auto next = spool_join.get_spool_2(slot);
            before[s] = next ? next->to_raw() : none;
            unusable |= uint8_t((!slot.is_enabled() || is_empty(s)) << s);
        }
        const Links after = automatic(before, used, unusable, same_spool);
        for (const auto slot : VirtualToolIndex::all()) {
            if (const uint8_t to = after[slot.to_raw()]; to != before[slot.to_raw()]) {
                spool_join.add_join(slot, VirtualToolIndex::from_raw(to));
            }
        }
    }

} // namespace

void apply_persistent_spool_joins() {
    // INDX : pas de MMU ; les relais entre têtes ne sont ni réglables à l'écran ni essayés : comme Prusa
    if (!HAS_MMU2() || !od3d_store().od3d_spool_join.get()) {
        return;
    }
    const uint8_t used = used_by_print();
    const auto is_used = [used](VirtualToolIndex slot) { return bool(used & (1 << slot.to_raw())); };
    // shortcut: un seul tour dans l'ordre des emplacements ; une chaîne réglée à rebours (4 → 2 puis 1 → 4) perd son 2e maillon, faire deux tours si on le voit
    for (const auto slot : VirtualToolIndex::all()) {
        const uint8_t target = od3d_store().od3d_spool_join_target.get(slot.to_raw());
        if (target >= VirtualToolIndex::count || spool_join.get_spool_2(slot)) {
            continue;
        }
        const auto to = VirtualToolIndex::from_raw(target);
        if (is_used(spool_join.get_first_spool_1_from_chain(slot)) && !is_used(to)) {
            // MAT-1 : une autre matière finirait la pièce à la température de la première (réglée quand les deux bobines
            // étaient pareilles, l'emplacement a changé depuis)
            if (!same_material(slot, to)) {
                log_warning(MMU2, "Spool join %u -> %u skipped: other material", unsigned(slot.to_raw() + 1), unsigned(target + 1));
                continue;
            }
            spool_join.add_join(slot, to); // refuse seul les boucles, les doublons et les emplacements désactivés
        }
    }
    apply_automatic_joins(used); // après les règles manuelles, qui gardent la priorité
}

void on_spool_runout([[maybe_unused]] VirtualToolIndex slot) {
#if HAS_FILAMENT_TRACKER()
    spool_usage::set_remaining(slot.to_raw(), 0); // le reste calculé (±5 %) la ferait choisir au départ suivant
#endif
}

} // namespace od3d
