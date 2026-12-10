/// @file
/// OneDrop3D (lot UI-0) : M2010, mesure de l'écran écrite sur la clé (gui/od3d/perf_od3d.hpp) ; S1 (10/12) : et la
/// marge de pile de chaque tâche.
#include "PrusaGcodeSuite.hpp"

#include <common/marlin_server.hpp>
#include <core/serial.h>
#include <feature/od3d/force_probe_od3d.hpp>
#include <gui/od3d/perf_od3d.hpp>
#include <FreeRTOS.h>
#include <heap.h>
#include <task.h>

#include <cstdio>
#include <cstdlib>

namespace {

/// S1 (PLAN_PERFORMANCES.md §4) : pile libre la plus basse de chaque tâche depuis le démarrage (le « high water mark »
/// de FreeRTOS), une ligne « # stack » par tâche à la fin du fichier ; « LOW » sous 500 octets. On lit, rien ne change.
/// Tableau des tâches pris sur le tas le temps de l'écriture (~36 o par tâche), pas sur la pile de Marlin.
bool dump_stacks(const char *path) {
    const UBaseType_t room = uxTaskGetNumberOfTasks() + 2; // une tâche peut naître entre les deux appels
    auto *tasks = static_cast<TaskStatus_t *>(malloc_fallible(room * sizeof(TaskStatus_t)));
    if (!tasks) {
        return false;
    }
    const UBaseType_t count = uxTaskGetSystemState(tasks, room, nullptr);
    FILE *f = fopen(path, "a");
    bool ok = f != nullptr;
    for (UBaseType_t i = 0; ok && i < count; ++i) {
        const unsigned long free_min = static_cast<unsigned long>(tasks[i].usStackHighWaterMark) * sizeof(StackType_t);
        ok = od3d::force_probe::csv_printf(f, "# stack %s: lowest free %lu B%s\n", tasks[i].pcTaskName, free_min, free_min < 500 ? " LOW" : "") > 0;
    }
    if (f) {
        ok &= fclose(f) == 0;
    }
    free(tasks);
    return ok;
}

} // namespace

/** \addtogroup G-Codes
 * @{
 */

/**
 *### M2010: OneDrop3D — mesure de l'écran
 *
 * Internal GCode (Réglages › Système › Diagnostic › « Mesure de l'écran sur la clé »)
 *
 *#### Usage
 *
 *    M2010
 *
 * Ajoute à /usb/OD3D_UI.CSV les dessins de l'écran gardés en RAM depuis le dernier M2010 (64 lignes au plus), puis
 * les oublie. Colonnes : t_ms, screen (vtable, à nommer avec utils/od3d/decode_ui_csv.py et l'ELF de la CI), cause
 * (k molette, t toucher, - aucune), input_ms (entrée → fin du dessin), draws, span_ms, draw_us, bytes, windows,
 * dma_wait_us. Puis une ligne « # stack <tâche>: lowest free <n> B » par tâche : sa pile libre la plus basse depuis
 * le démarrage (« LOW » sous 500 octets). Refusé pendant une impression.
 */
void PrusaGcodeSuite::M2010() {
    if (marlin_server::is_printing()) {
        SERIAL_ERROR_MSG("M2010: not while printing");
        return;
    }
    static constexpr const char *path = "/usb/OD3D_UI.CSV";
    if (!od3d::perf::dump(path) || !dump_stacks(path)) {
        SERIAL_ERROR_MSG("M2010: cannot write /usb/OD3D_UI.CSV");
    }
}

/** @}*/
