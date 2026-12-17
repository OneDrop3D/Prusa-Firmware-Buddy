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
#include <module/prusa/spool_join.hpp>
#include <option/has_loadcell.h>
#if HAS_LOADCELL()
    #include "pa_od3d.hpp"
#endif

LOG_COMPONENT_REF(MMU2);

namespace od3d::spool_remap {

namespace {

    constexpr uint8_t nothing = 0xff;

    bool window = false; ///< fil de Marlin : pas encore fermée pour cette impression
    std::atomic<bool> open_now = false;
    std::atomic<uint8_t> asked = nothing; ///< outil × 16 + emplacement
    std::atomic<bool> refused = false;

    /// Pas en ligne : sa pile ne pèse pas sur chaque tour de cycle()
    [[gnu::noinline]] bool apply(uint8_t tool, uint8_t slot) {
        using namespace spool_assign;
        const Order order = current_order();
        if (tool >= slots || slot >= slots || order[tool] >= slots) {
            return false;
        }
        if (order[tool] == slot) {
            return true;
        }
        // Les deux outils échangés gardent leur matière : jamais celle d'un autre, aux températures du fichier
        if (!same_material(read_spool(order[tool]), read_spool(slot))) {
            return false;
        }
        set_order(exchanged(order, tool, slot));
        spool_join.reset(); // les relais partaient des anciens emplacements
        apply_persistent_spool_joins();
        log_info(MMU2, "T%u moved to slot %u before its load", unsigned(tool), slot + 1u);
        return true;
    }

} // namespace

bool is_open() {
    return open_now;
}

void request(uint8_t tool, uint8_t slot) {
    refused = false;
    asked = uint8_t(tool << 4 | slot);
}

bool take_refused() {
    return refused.exchange(false);
}

void on_print_start(bool from_file_start) {
    const GCodeInfo &info = GCodeInfo::getInstance();
    window = from_file_start && info.get_first_tool() && !info.is_singletool_gcode() && !info.is_od3d_stylo();
    asked = nothing;
    refused = false;
}

void close() {
    window = false;
}

void step() {
    if (window) {
        window = stays_open(window, {
                                        .printing = marlin_server::is_printing(),
                                        .first_tool_pending = filament_memory::print_start_tool_change_pending(),
                                        .mmu_active = MMU2::mmu2.Enabled(),
#if HAS_LOADCELL()
                                        .pa_measuring = pa::auto_active() || pa::is_running(),
#endif
                                    });
    }
    // Ni pendant une pause, un arrêt ou une reprise, ni pendant une commande du MMU (changement de filament à la main)
    const bool open = window && marlin_vars().print_state == marlin_server::State::Printing && !MMU2::mmu2.commandInProgressManager.isCommandInProgress();
    open_now = open;
    if (const uint8_t ask = asked.exchange(nothing); ask != nothing && !(open && apply(ask >> 4, ask & 0xf))) {
        refused = true;
    }
}

} // namespace od3d::spool_remap
