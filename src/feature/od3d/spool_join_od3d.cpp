/// @file
#include "spool_join_od3d.hpp"

#include "spool_assign_od3d.hpp"
#include "spool_remap_od3d.hpp"
#include "spool_usage_od3d.hpp"

#include <atomic>
#include <feature/filament_sensor/filament_sensors_handler.hpp>
#include <feature/od3d/store_od3d.hpp>
#include <gcode_info.hpp>
#include <module/prusa/spool_join.hpp>

namespace od3d {

namespace {

    using namespace spool_join_math;
    static_assert(slots == VirtualToolIndex::count && slots == GcodeToolIndex::count);

    std::atomic<uint8_t> declined = 0; ///< emplacements retirés à l'écran d'association, un bit chacun (MMU-6)

    /// Emplacements employés par le fichier de l'impression, un bit chacun
    uint8_t used_by_print() {
        uint8_t tools = 0;
        for (const auto tool : GcodeToolIndex::all()) {
            tools |= uint8_t(GCodeInfo::getInstance().get_extruder_info(tool).used() << tool.to_raw());
        }
        return used_slots(spool_assign::current_order(), tools);
    }

    Links current_joins() {
        Links next;
        for (const auto slot : VirtualToolIndex::all()) {
            const auto to = spool_join.get_spool_2(slot);
            next[slot.to_raw()] = to ? to->to_raw() : none;
        }
        return next;
    }

    /// Pose ceux de after qui ne sont pas dans before
    void add_joins(const Links &before, const Links &after) {
        for (uint8_t s = 0; s < slots; ++s) {
            if (after[s] != before[s] && after[s] < slots) {
                spool_join.add_join(VirtualToolIndex::from_raw(s), VirtualToolIndex::from_raw(after[s])); // refuse seul un emplacement désactivé
            }
        }
    }

    /// Relais du départ, ajoutés à next : les règles des réglages, puis les automatiques (spool_join_math::planned)
    Links with_persistent(const Links &next, uint8_t used, uint8_t declined, const spool_assign::Spools &spools) {
        if (!od3d_store().od3d_spool_join.get()) {
            return next;
        }
        Links rules;
        uint8_t empty = 0;
        for (uint8_t s = 0; s < slots; ++s) {
            rules[s] = od3d_store().od3d_spool_join_target.get(s);
            empty |= uint8_t((spools[s].left_g == 0) << s); // bobine finie
        }
        return planned(
            next, used, declined, rules, empty,
            // MAT-1 : une autre matière finirait la pièce à la température de la première (règle posée quand les deux bobines
            // étaient pareilles, l'emplacement a changé depuis)
            [&](uint8_t a, uint8_t b) { return spool_assign::same_material(spools[a], spools[b]); },
            [&](uint8_t a, uint8_t b) { return spool_assign::same_spool(spools[a], spools[b]); });
    }

} // namespace

void apply_persistent_spool_joins() {
    const Links before = current_joins();
    add_joins(before, with_persistent(before, used_by_print(), declined, spool_assign::read_spools()));
}

void decline_join(VirtualToolIndex slot) {
    declined |= uint8_t(1 << slot.to_raw());
}

void decline_joins_of(VirtualToolIndex slot) {
    for (auto next = spool_join.get_spool_2(slot); next; next = spool_join.get_spool_2(*next)) {
        decline_join(*next);
    }
}

void forget_declined_joins() {
    declined = 0;
}

[[gnu::noinline]] void move_spool_joins(uint8_t a, uint8_t b) {
    const Links before = current_joins();
    const spool_assign::Spools spools = spool_assign::read_spools();
    const bool rules_on = od3d_store().od3d_spool_join.get();
    const Links kept = exchanged(before, a, b, used_by_print(), [&](uint8_t s, uint8_t to, uint8_t new_s, uint8_t new_to) {
        if (rules_on && od3d_store().od3d_spool_join_target.get(s) == to) {
            return false; // « Quand s est vide » vaut pour l'emplacement, pas pour l'outil : rejouée juste après s'il sert encore
        }
        // Deux bobines différentes : choisi à la main ou par Connect. Deux pareilles : elles doivent l'être encore (un relais
        // automatique et un relais choisi à la main ne se distinguent plus)
        return !spool_assign::same_spool(spools[s], spools[to]) || spool_assign::same_spool(spools[new_s], spools[new_to]);
    });
    const uint8_t still_declined = declined; // même impression : les retraits restent (MMU-6)
    spool_join.reset();
    declined = still_declined;
    add_joins(no_links, kept);
    apply_persistent_spool_joins();
}

std::array<int32_t, slots> left_with_joins(const spool_assign::Order &order, uint8_t used_tools) {
    const spool_assign::Spools spools = spool_assign::read_spools();
    const Links next = with_persistent(no_links, used_slots(order, used_tools), 0, spools);
    std::array<int32_t, slots> left;
    for (uint8_t s = 0; s < slots; ++s) {
        left[s] = chain_left(next, s, [&](uint8_t i) { return spools[i].left_g; });
    }
    return left;
}

void on_spool_runout(VirtualToolIndex slot) {
    spool_remap::close();
    // Faux contact du FINDA : il revoit le filament. Un filament cassé, ou un FINDA qui reste muet, ne se distingue pas
    // d'une bobine finie
    const bool empty = FSensors_instance().no_filament_surely(LogicalFilamentSensor::primary_runout);
    spool_usage::spool_ended(slot.to_raw(), empty, spool_join.get_spool_2(slot).has_value());
}

} // namespace od3d
