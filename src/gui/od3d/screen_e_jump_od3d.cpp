/// @file
#include "screen_e_jump_od3d.hpp"
#include "confirm_od3d.hpp"
#include "screen_calib_assistant_od3d.hpp" // confirm_stop_measure
#include "atelier_od3d.hpp" // Slot
#include <feature/od3d/pa_od3d.hpp> // flexible
#include "menu_items_od3d.hpp"
#include "menu_od3d.hpp" // section_tab

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filament.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <tool_index.hpp>
#include <window_msgbox.hpp>

namespace od3d {

namespace {

    bool loaded(uint8_t slot) {
        return Slot::read(slot).loaded;
    }

    style::Tone step_tone(const e_jump::Step &s) {
        switch (e_jump::state(s)) {
        case e_jump::StepState::clean:
            return style::Tone::ok;
        case e_jump::StepState::doubtful:
            return style::Tone::warning;
        case e_jump::StepState::stalled:
            return style::Tone::danger;
        }
        return style::Tone::neutral;
    }

} // namespace

// ---- Écran ----

ScreenEJump::ScreenEJump(uint8_t slot)
    : ui::PageScreen(true, ui::paint<EJumpModel, draw_e_jump>, &model, &model.chrome, style::page_area)
    , slot(slot)
    , header(this, _("Slot %d · Accel.").formatted(title_params, slot + 1), true)
    , action(this, foot_button(0, 0b101), tag_foot)
    , clear(this, foot_button(2, 0b101), tag_foot + 2)
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant la mesure
    model.foot.lines = e_jump_lines;
    model.foot.buttons[2] = { .label = ui::tr(N_("Prusa value")), .icon = &img::arrow_left_16x16, .look = ui::Look::outline }; // audit du 22/12, n° 108
    constexpr const char *labels[] = { N_("Safe jump"), N_("Max filament accel."), N_("Line accel. (est.)") };
    for (uint8_t i = 0; i < model.values.size(); ++i) {
        model.values[i] = { .label = ui::tr(labels[i]), .value = ui::raw(value_buf[i].data()) };
    }
    model.range = ui::raw(range_buf.data());
    shown = e_jump::status();
    shown_running = e_jump::is_running();
    shown_other = measure_running();
    shown_runs = e_jump::run_count();
    show_note();
    update();
    if (action.IsEnabled()) {
        action.SetFocus();
    } else if (window_t *first = GetFirstEnabledSubWin()) {
        first->SetFocus();
    }
}

void ScreenEJump::show_values() {
    const e_jump::Record rec = e_jump::record(slot);
    const bool has = rec.has_jump();
    if (has) {
        snprintf(value_buf[0].data(), value_buf[0].size(), "%s%.1f mm/s", (rec.flags & e_jump::Record::lower_bound) ? ">=" : "", double(rec.jump()));
    } else {
        _("Not measured").copyToRAM(value_buf[0].data(), value_buf[0].size());
    }
    // F avec le K de l'emplacement ; sans mesure, celle de Prusa ; K seulement dans le fichier : pas de chiffre
    const float f = e_jump::filament_accel_for(slot);
    if (std::isfinite(f)) {
        snprintf(value_buf[1].data(), value_buf[1].size(), "%ld mm/s\xC2\xB2", std::lround(f));
        snprintf(value_buf[2].data(), value_buf[2].size(), "%ld mm/s\xC2\xB2", std::lround(e_jump::line_accel(f)));
    } else {
        _("set by the file").copyToRAM(value_buf[1].data(), value_buf[1].size()); // audit du 22/12, n° 39
        strlcpy(value_buf[2].data(), "--", value_buf[2].size());
    }
    model.measured = has;

    // Une barre par palier, hauteur selon le saut ; neutre : pas encore fait (ou pas de mesure de cet emplacement)
    std::array<float, e_jump::max_steps> jumps;
    const size_t n = e_jump::jump_steps(jumps);
    snprintf(range_buf.data(), range_buf.size(), "%.0f-%.0f mm/s", double(jumps[0]), double(jumps[n - 1]));
    const e_jump::LastRun &run = e_jump::last_run();
    const size_t done = run.slot == slot ? std::min<size_t>(run.points, n) : 0;
    const auto percent = [&](float jump) { return uint8_t(std::lround(std::clamp(jump / jumps[n - 1], 0.f, 1.f) * 100.f)); };
    model.bar_count = uint8_t(std::min(n, model.bars.size()));
    for (size_t i = 0; i < model.bar_count; ++i) {
        model.bars[i] = { percent(jumps[i]), i < done ? step_tone(run.step[i]) : style::Tone::neutral };
    }
    model.stepped = done > 0;
    model.saved = has ? int8_t(percent(rec.jump())) : int8_t(-1); // saut gardé (marge comprise) : trait blanc
    mark(measure_body(e_jump_lines));
}

void ScreenEJump::show_note() {
    StringViewUtf8Parameters<24> params;
    char value[12];
    const bool mine = shown.slot == slot;
    if (shown_pending) {
        ::od3d::show_note(*this, model.foot, note_text, _("Starting..."), style::Tone::neutral, true);
        return;
    }
    if (shown_running && mine) {
        string_view_utf8 text;
        int8_t percent = -1;
        switch (shown.phase) {
        case e_jump::Phase::heating:
            text = _("Heating the nozzle to %d°").formatted(params, int(shown.temperature));
            break;
        case e_jump::Phase::measuring:
            snprintf(value, sizeof(value), "%.1f", double(shown.jump_e1) / 10.0);
            text = _("Extruder jump %s mm/s (%d/%d)").formatted(params, value, int(shown.step), int(shown.steps));
            percent = shown.steps ? int8_t(std::min(100, int(shown.step) * 100 / int(shown.steps))) : int8_t(-1);
            break;
        default:
            text = _("Homing and moving...");
            break;
        }
        ::od3d::show_note(*this, model.foot, note_text, text, style::Tone::neutral, true, percent);
        return;
    }
    string_view_utf8 text;
    style::Tone tone = style::Tone::neutral;
    if (shown_other) {
        text = _("Another measurement is running.");
    } else if (marlin_client::is_printing()) {
        text = _("Not while printing.");
        tone = style::Tone::warning;
    } else if (mine && shown.phase == e_jump::Phase::done) {
        // CALIB-21 : « >= » comme la carte quand le dernier palier passe encore
        snprintf(value, sizeof(value), "%s%.1f", (e_jump::record(slot).flags & e_jump::Record::lower_bound) ? ">=" : "", double(shown.jump_e1) / 10.0);
        text = _("Good: used for the next prints.\nSafe jump %s mm/s. Remove the purged filament.").formatted(params, value);
        tone = style::Tone::ok;
    } else if (mine && shown.phase == e_jump::Phase::failed && shown.error != e_jump::Error::not_loaded) {
        tone = style::Tone::danger;
        switch (shown.error) {
        case e_jump::Error::printing:
            text = _("Not while printing.");
            tone = style::Tone::warning;
            break;
        case e_jump::Error::homing:
            text = _("Homing failed.\nFree the head and the bed, then start again.");
            break;
        case e_jump::Error::heating:
            text = _("The nozzle or the bed did not heat up.\nNothing was changed. Start again.");
            break;
        case e_jump::Error::stopped:
            text = _("Measurement cancelled.");
            tone = style::Tone::neutral;
            break;
        case e_jump::Error::flexible:
            text = _("Flexible filament: not measured.");
            tone = style::Tone::warning;
            break;
        case e_jump::Error::too_low:
            text = _("Nothing saved: stalls from the first step.\nCheck the extruder, then start again.");
            break;
        default:
            text = _("Invalid request.");
            break;
        }
    } else if (pa::flexible(slot)) {
        text = _("Flexible filament: not measured.");
        tone = style::Tone::warning;
    } else if (!loaded(slot)) {
        text = _("This spool is not in the nozzle.\nLoad it to measure it.");
        tone = style::Tone::warning;
    } else {
        text = _("Faster prints, not finer ones. For a fine part, stay on the Prusa value. Measure: jumps at the purge spot, ~60 mm, 1 min."); // Q-3
    }
    ::od3d::show_note(*this, model.foot, note_text, text, tone);
}

void ScreenEJump::update() {
    const bool running = e_jump::is_running();
    const uint16_t runs = e_jump::run_count();
    if (pending && (running || runs != runs_at_request)) {
        pending = false;
    }
    const e_jump::Status s = e_jump::status();
    const bool finished = runs != shown_runs || (shown_running && !running);
    const bool other = measure_running();
    if (other != shown_other || running != shown_running || pending != shown_pending || !(s == shown) || finished) {
        shown_other = other;
        shown_running = running;
        shown_pending = pending;
        shown = s;
        shown_runs = runs;
        show_note();
        if (finished) {
            show_values();
        }
    }
    if (const uint16_t rev = e_jump::revision(); rev != shown_revision) {
        shown_revision = rev;
        show_values();
    }

    const bool ours = (running && s.slot == slot) || pending;
    const bool printing = marlin_client::is_printing();
    // ECR-2 : pas pendant l'assistant, l'accéléromètre peut être sur la buse
    const bool flexible = pa::flexible(slot); // audit du 22/12, n° 106 : « Démarrer » éteint, avec la raison
    show_action(*this, model.foot, action, ours, ours || (!other && !printing && !flexible && !calibration_assistant_active() && loaded(slot) && FilamentType::for_tool(VirtualToolIndex::from_raw(slot))), N_("Start"), &img::print_16x16, why_off(other, flexible ? ui::why::flexible : ui::why::load_first));
    enable_button(*this, model.foot, clear, 2, !running && !pending && e_jump::record(slot).has_jump(), running || pending ? ui::why::measuring : ui::why::prusa_already);
    spin_note(*this, model.chrome, model.foot);

    // Un élément désactivé ne garde pas le focus (le retour de l'en-tête, premier élément, ferait quitter l'écran)
    if (window_t *focused = get_focused_child_window(); !focused || !focused->IsEnabled()) {
        if (window_t *next = action.IsEnabled() ? &action : GetFirstEnabledSubWin()) {
            next->SetFocus();
        }
    }
}

void ScreenEJump::start() {
    if (!may_start_measure()) {
        return;
    }
    if (!loaded(slot)) {
        MsgBoxWarning(_("Load this spool into the nozzle to measure it."), Responses_Ok);
        return;
    }
    // Audit du 22/12, n° 112 : comme les autres mesures, la question avant de chauffer ; une autre a pu démarrer entre-temps
    if (!confirm(_("Start the measurement?\nThe bed must be clear. The nozzle heats up, the printer homes if needed, then purges about 60 mm of filament (1 min)."), style::Tone::neutral, ui::tr(N_("Start")), ui::tr(N_("Not now"))) || measure_running()) {
        return;
    }
    char gcode[16];
    snprintf(gcode, sizeof(gcode), "M2000 S%u", unsigned(slot));
    const uint16_t before = e_jump::run_count();
    if (marlin_client::gcode_try(gcode) == marlin_client::GcodeTryResult::Submitted) {
        runs_at_request = before;
        pending = true;
    }
}

void ScreenEJump::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::CHILD_CLICK: {
        switch (static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param))) {
        case tag_foot:
            // Le clic fait ce que dit le libellé affiché : « Annuler » devenu « Lancer » sous le doigt à la fin d'une mesure ne relance rien
            if (model.foot.buttons[0].look == ui::Look::outline) {
                if ((e_jump::is_running() || pending) && confirm_stop_measure()) { // pendant une série de l'assistant : il passe à la suivante
                    e_jump::request_stop();
                }
            } else {
                start();
            }
            break;
        case tag_foot + 2:
            // NAV-21 : l'effacement se confirme, « Non » d'office, comme le PA et la température minimale
            if (confirm(_("Go back to Prusa's value?\nThe acceleration measured for this spool will be lost."), style::Tone::danger, ui::tr(N_("Prusa value")), ui::tr(N_("Keep the measurement")))) { // n° 42
                e_jump::clear(slot); // F de Prusa au prochain changement d'outil ou de K
                show_values();
            }
            break;
        }
        update();
        return;
    }

    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param); // BUG-2 : la base reçoit tous les autres événements
}

// ---- Réglages › Fonctions OneDrop3D ----

MI_E_JUMP::MI_E_JUMP()
    : IWindowMenuItem(_("Filament accel.\nExtruder jump, loaded spool"), &img::wizard_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

uint8_t e_jump_slot(uint8_t fallback) {
    for (uint8_t i = 0; i < VirtualToolIndex::count; ++i) {
        if (loaded(i)) {
            return i;
        }
    }
    return fallback;
}

void MI_E_JUMP::click(IWindowMenu &) {
    Screens::Access()->Open(ScreenFactory::ScreenWithArg<ScreenEJump>(e_jump_slot()));
}

} // namespace od3d
