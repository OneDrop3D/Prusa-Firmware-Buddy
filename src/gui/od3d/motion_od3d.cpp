/// @file
#include "motion_od3d.hpp"

#include "sleep_gui_od3d.hpp"

#include <common/marlin_vars.hpp>
#include <feature/od3d/store_od3d.hpp>
#include <fsm/filament_change_phases.hpp>
#include <gui_invalidate.hpp>
#include <module/planner.h>
#include <option/has_mmu2.h>
#include <timing.h>

namespace od3d::motion {

namespace {
    /// Sous ce nombre de mouvements d'avance, l'impression a besoin de tout le processeur
    constexpr uint8_t low_queue = BLOCK_BUFFER_SIZE / 4;

    bool allowed() {
        return od3d_store().od3d_animations.get() && !sleep::screen_off()
            && !(marlin_vars().print_state == marlin_server::State::Printing && Planner::movesplanned() < low_queue);
    }
} // namespace

bool gui_step() {
    static uint32_t checked_ms = 0;
    const uint32_t now = ticks_ms();
    if (busy() || now - checked_ms >= 100) {
        checked_ms = now;
        allow(allowed());
    }
    if (!step(now)) {
        return false;
    }
    gui_invalidate();
    return true;
}

int spool_way(uint16_t phase) {
    using P = PhasesLoadUnload;
    switch (P(phase)) {
    case P::Inserting_stoppable:
    case P::Inserting_unstoppable:
    case P::LoadingToGears_stoppable:
    case P::LoadingToGears_unstoppable:
    case P::Loading_stoppable:
    case P::Loading_unstoppable:
    case P::Purging_stoppable:
    case P::Purging_unstoppable:
#if HAS_MMU2()
    case P::MMU_FeedingToFinda:
    case P::MMU_FeedingToBondtech:
    case P::MMU_FeedingToNozzle:
    case P::MMU_FeedingToFSensor:
    case P::MMU_LoadingFilament:
#endif
        return 1;
    case P::Unloading_stoppable:
    case P::Unloading_unstoppable:
    case P::Ejecting_stoppable:
    case P::Ejecting_unstoppable:
#if HAS_MMU2()
    case P::MMU_UnloadingToFinda:
    case P::MMU_UnloadingToPulley:
    case P::MMU_UnloadingFilament:
    case P::MMU_EjectingFilament:
    case P::MMU_RetractingFromFinda:
#endif
        return -1;
    default: // chauffe, questions, erreurs : le filament ne bouge pas
        return 0;
    }
}

} // namespace od3d::motion
