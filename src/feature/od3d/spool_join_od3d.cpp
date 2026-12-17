/// @file
#include "spool_join_od3d.hpp"
#include "spool_join_math_od3d.hpp"

#include "spool_assign_od3d.hpp"
#include "spool_usage_od3d.hpp"

#include <gcode_info.hpp>
#include <logging/log.hpp>
#include <module/prusa/spool_join.hpp>
#include <option/has_mmu2.h>
#include <tools_mapping.hpp>
#include <feature/od3d/store_od3d.hpp>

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

    void apply_automatic_joins(uint8_t used, const spool_assign::Spools &spools) {
        Links before;
        uint8_t unusable = 0;
        for (const auto slot : VirtualToolIndex::all()) {
            const uint8_t s = slot.to_raw();
            const auto next = spool_join.get_spool_2(slot);
            before[s] = next ? next->to_raw() : none;
            unusable |= uint8_t((!slot.is_enabled() || spools[s].left_g == 0) << s); // 0 g : bobine finie
        }
        const Links after = automatic(before, used, unusable, [&](uint8_t a, uint8_t b) { return spool_assign::same_spool(spools[a], spools[b]); });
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
    const spool_assign::Spools spools = spool_assign::read_spools();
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
            if (!spool_assign::same_material(spools[slot.to_raw()], spools[target])) {
                log_warning(MMU2, "Spool join %u -> %u skipped: other material", unsigned(slot.to_raw() + 1), unsigned(target + 1));
                continue;
            }
            spool_join.add_join(slot, to); // refuse seul les boucles, les doublons et les emplacements désactivés
        }
    }
    apply_automatic_joins(used, spools); // après les règles manuelles, qui gardent la priorité
}

void on_spool_runout(VirtualToolIndex slot) {
    spool_usage::set_remaining(slot.to_raw(), 0); // le reste calculé (±5 %) la ferait choisir au départ suivant
}

} // namespace od3d
