/// @file
#include "pause_reason_od3d.hpp"

#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <ctime>
#include <initializer_list>
#include <utility>

#include <async_job/async_job.hpp>
#include <common/marlin_server.hpp>
#include <common/marlin_vars.hpp>
#include <feature/od3d/force_probe_od3d.hpp>
#include <FreeRTOS.h>
#include <gcode/parser.h>
#include <gui/time_tools.hpp>
#include <i18n.h>
#include <option/has_mmu2.h>
#include <task.h>
#include <timing.h>
#if HAS_MMU2()
    #include <feature/prusa/MMU2/mmu2_mk4.h>
#endif

namespace od3d::pause_reason {

namespace {
    using marlin_server::State;

    std::atomic<const char *> asked_by = nullptr; ///< nom de la tâche (dans son TCB, jamais détruit)
    std::atomic<Reason> current = Reason::none;

    // Fil de Marlin seulement
    Tracker tracker;
    bool collision = false;

    /// Ce qui disparaît avec la pause (la tête part se garer, le MMU finit) ; le reste est lu en écrivant
    struct Row {
        time_t time;
        const char *by;
        std::array<float, 3> pos;
        int16_t code;
        int16_t nozzle;
        uint16_t mmu_error;
        Reason reason;
        char letter;
        uint8_t percent;
        uint8_t mmu_state, slot, next_slot, mmu_progress;
        bool finda, usb;
    };
    std::array<Row, 4> rows; ///< pleine : les plus anciennes restent, ce sont elles qui expliquent les suivantes
    uint8_t row_count = 0;
    /// Écrit les lignes ; Marlin n'y touche pas pendant ce temps. Une clé muette bloque 25 s, le chien de garde coupe à 4 s (B1)
    AsyncJob writer;

    Stage stage_of(State s) {
        switch (s) {
        case State::Printing:
        case State::Finishing_WaitIdle:
            return Stage::running;
        case State::Pausing_Begin:
        case State::Pausing_WaitIdle:
        case State::Pausing_ParkHead:
        case State::Paused:
        case State::MediaErrorRecovery_BufferData:
            return Stage::paused;
        case State::Resuming_BufferData:
        case State::Resuming_Begin:
        case State::Resuming_Reheating:
        case State::Resuming_ExecutingGCodeInterrupt:
        case State::Resuming_UnparkHead_XY:
        case State::Resuming_UnparkHead_ZE:
            return Stage::resuming;
        case State::CrashRecovery_Axis_NOK:
        case State::CrashRecovery_Repeated_Crash:
            return Stage::crash_choice;
        case State::PowerPanic_acFault:
        case State::PowerPanic_Resume:
        case State::PowerPanic_AwaitingResume:
            return Stage::power;
        default:
            return s >= State::CrashRecovery_Begin ? Stage::recovering : Stage::off;
        }
    }

    Reason first_active(std::initializer_list<std::pair<WarningType, Reason>> list) {
        for (const auto &[warning, reason] : list) {
            if (marlin_server::is_warning_active(warning)) {
                return reason;
            }
        }
        return Reason::none;
    }

    Causes causes(const char *by) {
        const bool button = by && strcmp(by, "display") == 0; // nom donné par main.cpp
        return {
            .collision = collision,
            .command = parser.command_letter == 'M' && (parser.codenum == 601 || parser.codenum == 25),
            .button = button,
            .remote = by && !button,
            .media = first_active({ { WarningType::USBFlashDiskError, Reason::usb }, { WarningType::GcodeCorruption, Reason::damaged }, { WarningType::NotDownloaded, Reason::not_downloaded } }),
            .fault = first_active({ { WarningType::HotendFanError, Reason::fan }, { WarningType::PrintFanError, Reason::fan }, { WarningType::HotendTempDiscrepancy, Reason::temperature },
                { WarningType::HeatBreakThermistorFail, Reason::temperature }, { WarningType::BuddyMCUMaxTemp, Reason::temperature } }),
        };
    }

    [[gnu::noinline]] void note(const char *by) {
        if (writer.is_active() || row_count == rows.size()) {
            return;
        }
        auto &vars = marlin_vars();
        rows[row_count++] = {
            .time = time_tools::get_local_time(),
            .by = by ? by : "",
            .pos = { vars.logical_curr_pos[0], vars.logical_curr_pos[1], vars.logical_curr_pos[2] },
            .code = int16_t(parser.codenum),
            .nozzle = int16_t(std::lround(vars.active_hotend().temp_nozzle.get())),
#if HAS_MMU2()
            .mmu_error = uint16_t(MMU2::mmu2.MMUCurrentErrorCode()),
#else
            .mmu_error = 0,
#endif
            .reason = tracker.reason(),
            .letter = parser.command_letter,
            .percent = vars.sd_percent_done,
#if HAS_MMU2()
            .mmu_state = uint8_t(MMU2::mmu2.State()),
            .slot = uint8_t(MMU2::mmu2.get_current_tool() + 1), // 0 : aucun
            .next_slot = uint8_t(MMU2::mmu2.get_tool_change_tool() + 1),
            .mmu_progress = uint8_t(MMU2::mmu2.Progress()),
            .finda = MMU2::mmu2.FindaDetectsFilament(),
#else
            .mmu_state = 0,
            .slot = 0,
            .next_slot = 0,
            .mmu_progress = 0,
            .finda = false,
#endif
            .usb = bool(vars.media_inserted),
        };
    }

    [[gnu::noinline]] void write_csv() {
        static constexpr const char *path = "/usb/OD3D_PAUS.CSV";
        FILE *probe = fopen(path, "r");
        const bool fresh = !probe;
        if (probe) {
            fclose(probe);
        }
        if (FILE *f = fopen(path, "a")) {
            using force_probe::csv_printf;
            if (fresh) {
                csv_printf(f, "time,reason,by,gcode,percent,x_mm,y_mm,z_mm,nozzle_c,mmu_state,slot,next_slot,mmu_progress,mmu_error,finda,usb,file\n");
            }
            std::array<char, 128> file; // FAT refuse les guillemets
            marlin_vars().media_LFN.copy_to(file.data(), file.size());
            for (uint8_t i = 0; i < row_count; ++i) {
                const Row &r = rows[i];
                if (r.time != time_tools::invalid_time) {
                    struct tm tm;
                    localtime_r(&r.time, &tm);
                    csv_printf(f, "%04d-%02d-%02d %02d:%02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
                }
                csv_printf(f, ",\"%s\",%s,%c%d,%u,%.1f,%.1f,%.2f,%d,", static_cast<const char *>(text(r.reason)), r.by, r.letter, int(r.code), unsigned(r.percent),
                    double(r.pos[0]), double(r.pos[1]), double(r.pos[2]), int(r.nozzle));
                csv_printf(f, "%u,%u,%u,%u,0x%04x,%d,%d,\"%s\"\n", unsigned(r.mmu_state), unsigned(r.slot), unsigned(r.next_slot), unsigned(r.mmu_progress),
                    unsigned(r.mmu_error), int(r.finda), int(r.usb), file.data());
            }
            fclose(f);
        }
        row_count = 0; // sans clé, perdues : pas d'essai à chaque tour
    }

} // namespace

texts::InFlash text(Reason reason) {
    switch (reason) {
    case Reason::button:
        return "button on the screen"; // jamais affiché
    case Reason::file:
        return N_("requested by the file");
    case Reason::remote:
        return N_("sent by Connect or PrusaLink");
    case Reason::usb:
        return N_("USB drive unreadable, retrying");
    case Reason::damaged:
        return N_("file damaged, retrying");
    case Reason::not_downloaded:
        return N_("file still arriving");
    case Reason::collision:
        return N_("the nozzle hit something");
    case Reason::fan:
        return N_("fan not turning");
    case Reason::temperature:
        return N_("wrong temperature");
    case Reason::crash:
        return N_("repeated collisions");
    case Reason::power:
        return N_("after a power failure");
    case Reason::not_resumed:
        return N_("resuming failed, try again");
    case Reason::mmu_silent:
        return N_("the MMU does not respond");
    case Reason::unknown:
        return N_("unknown reason");
    case Reason::none:
    case Reason::_count:
        break;
    }
    return "";
}

void asked() {
    asked_by = pcTaskGetName(nullptr);
}

void note_collision() {
    collision = true;
}

Reason shown() {
    return current;
}

void step(State state) {
    const Stage stage = stage_of(state);
#if HAS_MMU2()
    const bool mmu_silent = MMU2::mmu2.State() == MMU2::xState::Connecting && MMU2::mmu2.commandInProgressManager.isCommandInProgress();
#else
    constexpr bool mmu_silent = false;
#endif
    const char *by = nullptr;
    if (tracker.step(stage, mmu_silent, ticks_ms(), [&] {
            by = asked_by.exchange(nullptr);
            return causes(by);
        })) {
        note(by);
    }
    collision = false; // print_pause() change l'état tout de suite : prise au tour qui suit, ou la pause a été refusée
    if (stage != Stage::running) {
        asked_by = nullptr; // demande prise, ou refusée : elle n'explique pas la pause suivante
    }
    const Reason r = tracker.reason();
    current = r == Reason::button ? Reason::none : r;

    // Au repos seulement ; pas tant que Prusa essaie de relire la clé, par la même tâche de fond
    if (!writer.is_active() && row_count && marlin_server::printer_idle() && !marlin_server::is_processing() && marlin_vars().media_inserted && !is_media(r)) {
        writer.issue([](AsyncJobExecutionControl &) { write_csv(); });
    }
}

} // namespace od3d::pause_reason
