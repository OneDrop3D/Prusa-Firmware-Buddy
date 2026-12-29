/// @file
#include "accelerometer_guide_od3d.hpp"
#include "atelier_od3d.hpp" // try_gcode
#include "confirm_od3d.hpp"
#include "screen_calib_assistant_od3d.hpp" // calibration_assistant_active
#include <feature/od3d/accelerometer_od3d.hpp>
#include <feature/od3d/calib_assistant_od3d.hpp>
#include <feature/od3d/fan_response_od3d.hpp>
#include <feature/od3d/mpc_control_od3d.hpp>
#include <option/has_indx.h>
#include <option/has_input_shaper_calibration.h>
#include <option/has_loadcell.h>
#include <option/has_manual_belt_tuning.h>
#include <option/has_mmu2.h>
#if HAS_LOADCELL() && HAS_MMU2()
    #include <feature/od3d/e_jump_od3d.hpp>
    #include <feature/od3d/nozzle_expansion_od3d.hpp>
    #include <feature/od3d/pa_od3d.hpp>
    #include <feature/od3d/spool_calib_od3d.hpp>
#endif
#if HAS_MMU2()
    #include <feature/od3d/mmu_rub_od3d.hpp>
    #include <feature/od3d/mmu_speed_od3d.hpp>
#endif
#if HAS_MANUAL_BELT_TUNING() && HAS_INPUT_SHAPER_CALIBRATION()
    #include <feature/od3d/damping_od3d.hpp>
    #include <feature/od3d/speed_map_od3d.hpp>
#endif

#include <common/marlin_vars.hpp>
#include <gui.hpp>
#include <i18n.h>
#include <inc/MarlinConfig.h>
#include <marlin_client.hpp>
#include <module/motion.h>
#include <option/has_attachable_accelerometer.h>
#include <window_msgbox.hpp>
#include "spinner_od3d.hpp"
#include <timing.h>

namespace od3d {

bool ask_accelerometer_retry() {
    // CORE One L, INDX : l'accéléromètre est dans la tête, il n'y a rien à fixer
    return MsgBoxWarning(HAS_ATTACHABLE_ACCELEROMETER() ? _("The accelerometer does not answer or reads wrongly. Attach it to the nozzle and plug it in, then Retry.")
                                                        : _("The accelerometer in the printhead does not answer. Retry?"),
               Responses_RetryCancel)
        == Response::Retry;
}

string_view_utf8 accelerometer_fault(StringViewUtf8ParamBase &params) {
    const uint16_t answers = accel::answers;
    switch (accel::link(answers)) {
    case accel::Link::silent:
        break;
    case accel::Link::loose:
        return _("Loose contact of the accelerometer\nIt answered %d times out of %d.\n1. Unplug its connectors, then plug them back in.\n2. Put tape on the back of its board: it must not touch the nozzle.")
            .formatted(params, int(answers), int(accel::link_reads));
    case accel::Link::good:
        return _("The accelerometer answers well\nThe printer missed some readings. The cable looks good.\nTry again.");
    }
    return _("The accelerometer does not answer\n1. Check its cable and its connectors.\n2. Put tape on the back of its board: it must not touch the nozzle.");
}

void accelerometer_asked() {
    if (HAS_ATTACHABLE_ACCELEROMETER()) {
        accel::mounted = accel::Mounted::asked;
    }
}

void accelerometer_removed() {
    accel::mounted = accel::Mounted::removed;
}

bool accelerometer_off_nozzle() {
    if (accel::maybe_on_nozzle() && confirm(N_("Is the accelerometer removed from the nozzle? It must not heat, print or touch the bed with it."), style::Tone::warning, N_("Yes, it's removed"), N_("No, still there"))) {
        accelerometer_removed();
    }
    return !accel::maybe_on_nozzle();
}

void accelerometer_step() {
    static uint32_t since = 0;
    if (!accel::question_due) {
        since = ticks_ms();
    } else if (gui_get_nesting() == 1 && !marlin_vars().is_processing.get() && !calibration_assistant_active() // il y est pour de bon
        && ticks_diff(ticks_ms(), since) >= 500) { // la page suivante est dessinée
        accel::question_due = false;
        (void)accelerometer_off_nozzle();
    }
}

void accelerometer_reminder() {
    if (accel::maybe_on_nozzle() && !calibration_assistant_active()) {
        show_notice(_("Remove the\naccelerometer"));
    }
}

const char *accelerometer_homing_text() {
    if (!axes_need_homing()) { // lu dans les octets de Marlin (autre tâche), comme l'écran Déplacer les axes
        return nullptr;
    }
    if (!HAS_ATTACHABLE_ACCELEROMETER()) {
        return marlin_vars().is_processing.get() ? N_("Homing, please wait...") : N_("Start homes the printer first.");
    }
    return marlin_vars().is_processing.get() ? N_("Homing without the accelerometer, please wait...")
                                             : N_("Keep the accelerometer off the nozzle for now. Start homes the printer first.");
}

bool accelerometer_homed_or_home() {
    if (!axes_need_homing()) {
        return true;
    }
    if (!marlin_vars().is_processing.get() && accelerometer_off_nozzle()) {
        // Comme l'assistant : chauffe coupée, ventilateur si chaude, origine, tête au centre ; ces écrans n'attendent pas que
        // la buse refroidisse : le ventilateur s'arrête après l'origine (CALIB-7 : il restait à 100 %)
        if (try_gcode("M1989 H")) {
            (void)try_gcode("M107");
        }
    }
    return false;
}

// ---- Écrans de mesure ----

bool may_start_measure(float max_nozzle_c) {
    if (marlin_client::is_printing()) {
        warn_box(N_("Not while printing."));
        return false;
    }
    if (marlin_vars().is_processing.get() || calibration_assistant_active()) { // H18-4 : et pas en parallèle d'une série de l'assistant
        // CALIB-9 : comme l'assistant (ECR-1) : mise en file derrière un G-code long (une autre mesure, un chargement), la
        // mesure partirait seule des minutes plus tard, sans personne devant
        warn_box(ui::why::busy);
        return false;
    }
    auto &hotend = marlin_vars().active_hotend();
    if (hotend.temp_nozzle.get() > max_nozzle_c || hotend.target_nozzle.get() > max_nozzle_c) {
        warn_box(N_("Let the nozzle cool below 50°C, then start again."));
        return false;
    }
    return max_nozzle_c != std::numeric_limits<float>::infinity() || accelerometer_off_nozzle();
}

bool measure_running() {
    return calibration_series_running() || fan_response::is_running()
#if !HAS_INDX() // régulation MPC (OD3D_MPCTEMP)
        || mpc::tune_status().running
#endif
#if HAS_LOADCELL() && HAS_MMU2()
        || pa::is_running() || calib::is_running() || e_jump::is_running() || nozzle_expansion::is_running()
#endif
#if HAS_MMU2()
        || mmu_speed::is_running() || mmu_rub::is_running()
#endif
#if HAS_MANUAL_BELT_TUNING() && HAS_INPUT_SHAPER_CALIBRATION()
        || damping::is_running() || speed_map::is_running()
#endif
        ;
}

void show_note(ui::Targets &screen, MeasureFoot &foot, std::span<char> buffer, const string_view_utf8 &text, style::Tone tone, bool busy, int8_t percent) {
    text.copyToRAM(buffer.data(), buffer.size());
    foot.note = ui::raw(buffer.data());
    foot.tone = tone;
    foot.busy = busy;
    foot.percent = percent;
    screen.mark(note_slot(foot.lines));
}

const char *why_off(bool busy, const char *reason) {
    return marlin_client::is_printing() ? ui::why::printing : busy || calibration_assistant_active() ? ui::why::measuring
                                                                                                     : reason;
}

void enable_button(ui::Targets &screen, MeasureFoot &foot, ui::Zone &zone, uint8_t i, bool enabled, const char *reason) {
    zone.enable(enabled, reason); // marque sa place si elle change ; la raison suit même sans changement
    const uint8_t bit = uint8_t(1u << i);
    if (bool(foot.enabled & bit) == enabled) {
        return;
    }
    foot.enabled = enabled ? uint8_t(foot.enabled | bit) : uint8_t(foot.enabled & ~bit);
    screen.mark(foot_button(foot, i));
}

namespace {
    bool stopping = false; ///< stop_asked(), jusqu'à la fin de la mesure
    uint8_t stopped_index = 0; ///< l'étape de l'assistant visée : une autre étape (CAL-14) n'est pas « Annulation... »
    uint16_t stopped_runs = 0;

    bool same_step_as_stop() {
        const calib_assistant::Progress p = calib_assistant::progress();
        return p.index == stopped_index && p.runs == stopped_runs;
    }
}

void stop_asked() {
    const calib_assistant::Progress p = calib_assistant::progress();
    stopped_index = p.index;
    stopped_runs = p.runs;
    stopping = true;
}

void show_action(ui::Targets &screen, MeasureFoot &foot, ui::Zone &zone, bool busy, bool enabled, const char *msgid, const img::Resource *icon, const char *reason) {
    stopping = stopping && busy && same_step_as_stop();
    auto want = action_button(busy, msgid, icon);
    if (stopping) {
        want.label = ui::tr(N_("Stopping..."));
    }
    if (!(foot.buttons[0].label == want.label) || foot.buttons[0].look != want.look) {
        foot.buttons[0] = want;
        screen.mark(foot_button(foot, 0));
    }
    enable_button(screen, foot, zone, 0, enabled, reason ? reason : why_off(true)); // aucune mesure pendant une impression
}

void spin_note(ui::Targets &screen, ui::Chrome &chrome, const MeasureFoot &foot) {
    if (!foot.busy || foot.percent >= 0) {
        return;
    }
    if (const uint8_t step = spinner::step_at(ticks_ms()); step != chrome.spin) {
        chrome.spin = step;
        screen.mark(note_ring(foot));
    }
}

} // namespace od3d
