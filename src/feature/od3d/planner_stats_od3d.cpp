/// @file
#include "planner_stats_od3d.hpp"

#include <feature/od3d/e_skips_od3d.hpp>
#include <feature/od3d/force_probe_od3d.hpp>
#include <feature/od3d/mesh_memory_od3d.hpp>
#include <feature/od3d/origin_check_od3d.hpp>
#include <feature/precise_stepping/precise_stepping.hpp>
#include <feature/print_status_message/print_status_message_mgr.hpp>
#include <common/marlin_vars.hpp>
#include <module/printcounter.h>
#include <option/has_mmu2.h>
#include <option/has_nozzle_cleaner_lite.h>
#include <timing.h>
#include <version/version.hpp>

#if HAS_MMU2()
    #include <feature/prusa/MMU2/mmu2_mk4.h>
#endif

#include <array>
#include <cmath>
#include <cstdio>

namespace od3d::planner_stats {

namespace {
    Counts at_start;
    bool armed = false; ///< finalize_print() repasse à la réimpression : une seule ligne par impression

    constexpr uint32_t step_interval_ms = 250;
    Timeline timeline;
    uint32_t last_step_ms = 0;
    uint16_t toolchanges_at_start = 0;

    Phase phase_of(PrintStatusMessage::Type type) {
        using T = PrintStatusMessage::Type;
        switch (type) {
        case T::none:
        case T::custom: // M117, messages de Marlin : pas une étape
            return Phase::none;
        case T::waiting_for_hotend_temp:
        case T::waiting_for_bed_temp:
#if HAS_CHAMBER_API()
        case T::waiting_for_chamber_temp:
#endif
            return Phase::heat;
        case T::absorbing_heat:
            return Phase::soak;
        case T::homing:
        case T::homing_retrying:
        case T::homing_refining:
        case T::recalibrating_home:
        case T::calibrating_axis:
            return Phase::home;
        case T::probing_bed:
        case T::additional_probing:
        case T::bed_aligning:
            return Phase::probe;
#if ENABLED(PROBE_CLEANUP_SUPPORT)
        case T::nozzle_cleaning:
#endif
#if HAS_NOZZLE_CLEANER()
        case T::nozzle_cleaner:
#endif
#if HAS_NOZZLE_CLEANER_LITE()
        case T::nozzle_cleaner_lite:
#endif
            return Phase::clean;
        default:
            return Phase::other;
        }
    }

    uint16_t toolchange_count() {
#if HAS_MMU2()
        return MMU2::mmu2.ToolChangeCounter();
#else
        return 0; // shortcut: changements de tête de l'INDX pas comptés ; à ajouter si on mesure l'INDX
#endif
    }

    bool toolchange_in_progress() {
#if HAS_MMU2()
        const auto &cip = MMU2::mmu2.commandInProgressManager;
        return cip.isCommandInProgress() && cip.commandInProgress() == MMU2::CommandInProgress::ToolChange;
#else
        return false;
#endif
    }

    Counts now() {
        return {
            PreciseStepping::planner_block_count.load(std::memory_order_relaxed),
            PreciseStepping::planner_unoptimized_count.load(std::memory_order_relaxed),
            PreciseStepping::stall_count.load(std::memory_order_relaxed),
        };
    }
} // namespace

void on_print_start() {
    at_start = now();
    e_skips::journal.reset();
    armed = true;
    timeline = {};
    last_step_ms = ticks_ms();
    toolchanges_at_start = toolchange_count();
}

void step() {
    if (!armed) {
        return;
    }
    const uint32_t now_ms = ticks_ms();
    const uint32_t dt_ms = now_ms - last_step_ms;
    if (dt_ms < step_interval_ms) {
        return;
    }
    last_step_ms = now_ms;
    timeline.add(dt_ms, phase_of(print_status_message().current_message().message.type), toolchange_in_progress());
}

void on_print_end(bool finished) {
    if (!armed) {
        return;
    }
    armed = false;
    const Counts c = now() - at_start;
    if (c.blocks == 0) {
        return; // arrêtée avant le premier mouvement
    }
    static constexpr const char *path = "/usb/OD3D_PLAN.CSV";
    FILE *probe = fopen(path, "r");
    const bool fresh = !probe;
    if (probe) {
        fclose(probe);
    }
    FILE *f = fopen(path, "a");
    if (!f) {
        return; // pas de clé : rien à garder
    }
    std::array<char, 96> name;
    marlin_vars().media_LFN.copy_to(name.data(), name.size());
    for (char &ch : name) {
        ch = (ch == '"') ? '\'' : ch; // le nom reste un seul champ CSV
    }
    // En morceaux : csv_printf s'arrête à 255 caractères. Colonnes nouvelles toujours à la fin : un fichier commencé par
    // une version d'avant garde son en-tête (l'effacer pour repartir d'un en-tête complet)
    if (fresh) {
        force_probe::csv_printf(f, "firmware,finished,minutes,blocks,unoptimized,unoptimized_permille,stalls,file,");
        force_probe::csv_printf(f, "start_s,heat_s,soak_s,home_s,probe_s,clean_s,other_s,later_s,toolchanges,toolchange_s,");
        force_probe::csv_printf(f, "bed_bump_um,bed_bump_kept,e_skips,e_front_max,origin_checks,origin_failed,origin_fixed,origin_um\n");
    }
    force_probe::csv_printf(f, "%s,%d,%lu,%lu,%lu,%lu,%lu,\"%s\",", version::project_version_full, finished ? 1 : 0,
        static_cast<unsigned long>(print_job_timer.duration() / 60), static_cast<unsigned long>(c.blocks),
        static_cast<unsigned long>(c.unoptimized), static_cast<unsigned long>(unoptimized_permille(c)),
        static_cast<unsigned long>(c.stalls), name.data());
    const Timeline &t = timeline;
    force_probe::csv_printf(f, "%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%u,%lu,", static_cast<unsigned long>((t.start_ms + 500) / 1000),
        static_cast<unsigned long>(t.seconds(Phase::heat)), static_cast<unsigned long>(t.seconds(Phase::soak)),
        static_cast<unsigned long>(t.seconds(Phase::home)), static_cast<unsigned long>(t.seconds(Phase::probe)),
        static_cast<unsigned long>(t.seconds(Phase::clean)), static_cast<unsigned long>(t.seconds(Phase::other)),
        static_cast<unsigned long>((t.later_ms + 500) / 1000), unsigned(uint16_t(toolchange_count() - toolchanges_at_start)),
        static_cast<unsigned long>((t.toolchange_ms + 500) / 1000));
    const mesh_memory::Highest bed = mesh_memory::highest_point();
    force_probe::csv_printf(f, "%d,%d,%lu,%ld,", int(bed.um), bed.kept ? 1 : 0, static_cast<unsigned long>(e_skips::journal.count()),
        std::lround(e_skips::journal.highest_front()));
#if HAS_NOZZLE_CLEANER_LITE()
    const origin_check::Report o = origin_check::report();
#else
    const origin_check::Report o;
#endif
    force_probe::csv_printf(f, "%u,%u,%u,%ld\n", unsigned(o.checks), unsigned(o.failed), unsigned(o.fixed), std::lround(o.largest_mm * 1000));
    fclose(f);
}

} // namespace od3d::planner_stats
