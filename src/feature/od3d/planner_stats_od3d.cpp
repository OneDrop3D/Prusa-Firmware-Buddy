/// @file
#include "planner_stats_od3d.hpp"

#include <feature/od3d/force_probe_od3d.hpp>
#include <feature/precise_stepping/precise_stepping.hpp>
#include <common/marlin_vars.hpp>
#include <module/printcounter.h>
#include <version/version.hpp>

#include <array>
#include <cstdio>

namespace od3d::planner_stats {

namespace {
    Counts at_start;
    bool armed = false; ///< finalize_print() repasse à la réimpression : une seule ligne par impression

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
    armed = true;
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
    if (fresh) {
        force_probe::csv_printf(f, "firmware,finished,minutes,blocks,unoptimized,unoptimized_permille,stalls,file\n");
    }
    force_probe::csv_printf(f, "%s,%d,%lu,%lu,%lu,%lu,%lu,\"%s\"\n", version::project_version_full, finished ? 1 : 0,
        static_cast<unsigned long>(print_job_timer.duration() / 60), static_cast<unsigned long>(c.blocks),
        static_cast<unsigned long>(c.unoptimized), static_cast<unsigned long>(unoptimized_permille(c)),
        static_cast<unsigned long>(c.stalls), name.data());
    fclose(f);
}

} // namespace od3d::planner_stats
