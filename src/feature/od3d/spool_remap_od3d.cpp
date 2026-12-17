/// @file
#include "spool_remap_od3d.hpp"

#include "filament_memory_od3d.hpp"
#include "spool_assign_od3d.hpp"
#include "spool_join_od3d.hpp"

#include <atomic>
#include <common/marlin_vars.hpp>
#include <feature/prusa/MMU2/mmu2_mk4.h>
#include <gcode_info.hpp>
#include <logging/log.hpp>
#include <marlin_server.hpp>
#include <option/has_loadcell.h>
#if HAS_LOADCELL()
    #include "pa_od3d.hpp"
#endif

LOG_COMPONENT_REF(MMU2);

namespace od3d::spool_remap {

namespace {

    constexpr uint8_t nothing = 0xff;

    Window window; ///< fil de Marlin
    std::atomic<bool> possible = false;
    std::atomic<bool> open_now = false;
    std::atomic<uint8_t> asked = nothing; ///< outil × 16 + emplacement
    std::atomic<Refusal> refusal = Refusal::none;

    /// Pas en ligne : sa pile ne pèse pas sur chaque tour de cycle()
    [[gnu::noinline]] Refusal apply(uint8_t tool, uint8_t slot) {
        using namespace spool_assign;
        const Order order = current_order();
        if (tool >= slots || slot >= slots || order[tool] >= slots) {
            return Refusal::busy;
        }
        const uint8_t from = order[tool];
        if (from == slot) {
            return Refusal::none;
        }
        // Les deux outils échangés gardent leur matière : jamais celle d'un autre, aux températures du fichier
        if (!same_material(read_spool(from), read_spool(slot))) {
            return Refusal::other_material;
        }
        set_order(exchanged(order, tool, slot));
        move_spool_joins(from, slot);
        log_info(MMU2, "T%u moved to slot %u before its load", unsigned(tool), slot + 1u);
        return Refusal::none;
    }

} // namespace

bool is_possible() {
    return possible;
}

bool is_open() {
    return open_now;
}

void request(uint8_t tool, uint8_t slot) {
    refusal = Refusal::none;
    asked = uint8_t(tool << 4 | slot);
}

void refuse(Refusal why) {
    refusal = why;
}

Refusal take_refusal() {
    return refusal.exchange(Refusal::none);
}

void on_print_start(bool from_file_start) {
    const GCodeInfo &info = GCodeInfo::getInstance();
    window.open(from_file_start && info.get_first_tool() && !info.is_singletool_gcode() && !info.is_od3d_stylo());
    possible = window.state() == Refusal::none;
    asked = nothing;
    refusal = Refusal::none;
}

void close() {
    window.close(Refusal::too_late);
}

void step() {
    if (window.state() == Refusal::none) {
        window.step({
            .printing = marlin_server::is_printing(),
            .first_tool_pending = filament_memory::print_start_tool_change_pending(),
            .mmu_active = MMU2::mmu2.Enabled(),
#if HAS_LOADCELL()
            .pa_measuring = pa::auto_active() || pa::is_running(),
#endif
        });
    }
    Refusal now = window.state();
    possible = now == Refusal::none;
    // Ni pendant une pause, un arrêt ou une reprise, ni pendant une commande du MMU (changement de filament à la main)
    if (now == Refusal::none && (marlin_vars().print_state != marlin_server::State::Printing || MMU2::mmu2.commandInProgressManager.isCommandInProgress())) {
        now = Refusal::busy;
    }
    open_now = now == Refusal::none;
    if (const uint8_t ask = asked.exchange(nothing); ask != nothing) {
        refusal = now == Refusal::none ? apply(ask >> 4, ask & 0xf) : now;
    }
}

} // namespace od3d::spool_remap
