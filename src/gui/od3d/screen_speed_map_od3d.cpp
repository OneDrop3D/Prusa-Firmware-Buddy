/// @file
#include "screen_speed_map_od3d.hpp"
#include "screen_calib_assistant_od3d.hpp" // confirm_stop_measure
#include "accelerometer_guide_od3d.hpp"
#include <option/has_attachable_accelerometer.h>
#include "menu_items_od3d.hpp"
#include "menu_od3d.hpp"

#include <algorithm>
#include <cmath>
#include <common/marlin_vars.hpp>
#include <cstdio>
#include <feature/od3d/calib_registry_od3d.hpp> // durée de la mesure
#include <feature/od3d/wall_speed_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <window_msgbox.hpp>

namespace od3d {

namespace {

    using speed_map::axis_count;
    using speed_map::speed_count;

    /// Échelle commune aux deux axes : on compare X et Y
    float common_scale(const speed_map::Map &m) {
        float scale = 0.f;
        for (uint8_t a = 0; a < axis_count; ++a) {
            for (size_t i = 0; i < std::min<size_t>(m.points[a], speed_count); ++i) {
                if (std::isfinite(m.rms[a][i])) {
                    scale = std::max(scale, m.rms[a][i]);
                }
            }
        }
        return scale * 1.05f;
    }

    /// Mesure finie : les vitesses critiques ont un sens
    bool finished() {
        return !speed_map::is_running() && speed_map::status() == speed_map::Status::done;
    }

} // namespace

// ---- Écran ----

ScreenSpeedMap::ScreenSpeedMap()
    : ui::PageScreen(true, ui::paint<SpeedModel, draw_speed>, &model, &model.chrome, style::page_area)
    , header(this, ui::tr(N_("Critical speeds")), true)
    , action(this, foot_button(0, 0b001), tag_foot)
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant la mesure
    model.foot.lines = speed_lines;
    model.bar_count = uint8_t(std::min(speed_count, model.axes[0].bars.size()));
    for (uint8_t a = 0; a < axis_count; ++a) {
        model.axes[a].title = ui::tr(a == 0 ? N_("X axis") : N_("Y axis"));
        model.axes[a].note = ui::raw(axis_notes[a].data());
    }
    update(); // warned_accelerometer vaut true : aucun dialogue depuis le constructeur (Screens::Get() y est nul)
    action.SetFocus();
}

void ScreenSpeedMap::show_values() {
    const speed_map::Map &m = speed_map::last();
    const float scale = common_scale(m);
    for (uint8_t a = 0; a < axis_count; ++a) {
        SpeedModel::Axis &axis = model.axes[a];
        // Jusqu'au résultat : de quelle vitesse à quelle vitesse vont les barres
        snprintf(axis_notes[a].data(), axis_notes[a].size(), "%d-%d mm/s", int(speed_map::speed_start), int(speed_map::speed_end));
        axis.note_tone = style::Tone::neutral;
        std::array<bool, speed_count> critical {};
        if (finished()) {
            std::array<uint8_t, speed_map::max_critical> idx;
            const size_t n = speed_map::critical(m, a, idx);
            if (n == 0) {
                ui::copy_tr(axis_notes[a], N_("No critical speed"));
            } else {
                char list[32];
                speed_map::format_speeds(std::span<const uint8_t>(idx.data(), n), speed_map::speed_start, speed_map::speed_step, list, sizeof(list));
                ui::copy_tr(axis_notes[a], N_("Avoid: %s mm/s"), list);
                axis.note_tone = style::Tone::accent;
            }
            for (size_t i = 0; i < n; ++i) {
                critical[idx[i]] = true;
            }
        }
        // Une barre par vitesse, sur une échelle commune ; de l'accent : les vitesses critiques
        const size_t valid = std::min<size_t>(m.points[a], speed_count);
        for (size_t i = 0; i < model.bar_count; ++i) {
            axis.bars[i] = { uint8_t(i < valid ? speed_map::bar_height(m.rms[a][i], scale, 100) : 0), critical[i] ? style::Tone::accent : style::Tone::neutral };
        }
        mark(speed_well(a));
    }
}

void ScreenSpeedMap::show_info() {
    const auto say = [this](const char *msgid, style::Tone tone = style::Tone::neutral) { show_note(*this, model.foot, note_text, _(msgid), tone); };
    using speed_map::Status;
    StringViewUtf8Parameters<16> params;
    if (shown_pending) {
        show_note(*this, model.foot, note_text, _("Starting..."), style::Tone::neutral, true);
        return;
    }
    if (shown_running) {
        show_note(*this, model.foot, note_text,
            _("Measuring %c axis\n%d%%, about %d min left").formatted(params, shown_axis == 0 ? 'X' : 'Y', int(shown_progress), minutes_to_go(calib_registry::entry(calib_registry::Test::speed_map).minutes, shown_progress)), style::Tone::neutral, true,
            int8_t(shown_progress));
        return;
    }
    const string_view_utf8 start_text = shown_homing ? _(shown_homing)
                                                     : (HAS_ATTACHABLE_ACCELEROMETER() ? _("Attach the accelerometer to the nozzle.\nThen Start: X and Y, about 4 min.") : _("Start: X and Y, about 4 min."));
    switch (shown_status) {
    case Status::idle:
    case Status::running:
    case Status::not_homed: // perdue depuis : jamais refaite accéléromètre fixé
        if (!shown_homing) {
            accelerometer_asked(); // la note demande de le fixer : il y est peut-être avant « Démarrer »
        }
        show_note(*this, model.foot, note_text, start_text);
        break;
    case Status::done: {
        const speed_map::Map &m = speed_map::last();
        std::array<uint8_t, speed_map::max_critical> idx;
        const bool any = speed_map::critical(m, 0, idx) > 0 || speed_map::critical(m, 1, idx) > 0;
        // Au-dessus de reliable_speed(), l'accéléromètre ne voit plus la vibration des pas : une barre haute compte, son
        // absence ne prouve rien
        show_note(*this, model.foot, note_text,
            (any ? (wall_speed::enabled ? _("Good: the speeds to avoid are in color.\nThe visible walls now skip them. Above %d mm/s, the measurement is less sure.")
                                        : _("Good: the speeds to avoid are in color.\nDo not choose them in the slicer. Above %d mm/s, the measurement is less sure."))
                 : _("Good: no critical speed.\nChecked up to %d mm/s, the limit of the accelerometer."))
                .formatted(params, int(speed_map::reliable_speed())),
            style::Tone::ok);
        break;
    }
    case Status::stopped:
        say(N_("Measurement cancelled."));
        break;
    case Status::printing:
        say(N_("Not while printing."), style::Tone::warning);
        break;
    case Status::hot_nozzle:
        say(N_("Nozzle too hot.\nWait until it is below 50°C, then start again."), style::Tone::warning);
        break;
    case Status::no_accelerometer:
        say(N_("Accelerometer not responding.\nCheck its cable and its mount, then start again."), style::Tone::danger);
        break;
    case Status::failed:
        say(N_("Measurement failed.\nCheck the accelerometer, then start again."), style::Tone::danger);
        break;
    case Status::no_room:
        say(N_("No room on this axis"), style::Tone::danger);
        break;
    case Status::no_dock:
        say(N_("Please calibrate the docks first."), style::Tone::warning); // texte de Prusa (INDX)
        break;
    }
}

void ScreenSpeedMap::update() {
    const bool now_running = speed_map::is_running();
    if (pending && (now_running || speed_map::run_count() != runs_at_request)) {
        pending = false;
    }
    const speed_map::Status s = speed_map::status();
    const uint8_t axis = speed_map::current_axis();
    const uint8_t progress = speed_map::progress_percent();
    const uint16_t revision = speed_map::revision();

    if (revision != shown_revision) {
        shown_revision = revision;
        const bool curve = std::ranges::any_of(speed_map::last().points, [](auto n) { return n > 0; });
        if (curve != model.curve) {
            model.curve = curve;
            mark(measure_body(speed_lines)); // l'explication passe entre les deux graphiques
        }
        show_values();
    }

    const char *homing = now_running || pending ? nullptr : accelerometer_homing_text();
    if (now_running != shown_running || pending != shown_pending || s != shown_status || axis != shown_axis || progress != shown_progress || homing != shown_homing) {
        if (shown_running && !now_running) {
            accelerometer_reminder();
        }
        shown_running = now_running;
        shown_pending = pending;
        shown_status = s;
        shown_axis = axis;
        shown_homing = homing;
        shown_progress = progress;
        show_info();
    }
    const bool busy = now_running || pending;
    // Éteint aussi derrière une autre mesure ou l'assistant qui attend (audit du 22/12, n° 111)
    show_action(*this, model.foot, action, busy, busy || (!marlin_client::is_printing() && !measure_running() && !calibration_assistant_active()), N_("Start"), &img::print_16x16);
    spin_note(*this, model.chrome, model.foot);

    // ACC-1 (une fois par mesure) : refusée sans bouger, l'accéléromètre ne répond pas
    if (!now_running && !pending && s == speed_map::Status::no_accelerometer && !warned_accelerometer && !HasDialog()) {
        warned_accelerometer = true;
        if (ask_accelerometer_retry()) {
            start();
        }
    }
}

void ScreenSpeedMap::start() {
    if (!may_start_measure(speed_map::max_nozzle_temperature)) {
        return;
    }
    if (!accelerometer_homed_or_home()) {
        return; // origine d'abord, accéléromètre pas encore fixé : l'écran demande ensuite de le fixer
    }
    // ACC-1 : M1993 vérifie l'accéléromètre avant tout mouvement ; s'il ne répond pas, update() guide l'utilisateur
    const uint16_t before = speed_map::run_count();
    if (marlin_client::gcode_try("M1993") == marlin_client::GcodeTryResult::Submitted) {
        accelerometer_asked(); // n° 30 : son retrait est demandé avant toute chauffe, même hors de l'assistant
        runs_at_request = before;
        pending = true;
        warned_accelerometer = false;
    }
}

void ScreenSpeedMap::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::CHILD_CLICK: {
        const uint8_t tag = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        if (tag == tag_foot) {
            // Le clic fait ce que dit le libellé affiché : « Annuler » devenu « Lancer » sous le doigt à la fin d'une mesure ne relance rien
            if (model.foot.buttons[0].look == ui::Look::outline) {
                if ((speed_map::is_running() || pending) && confirm_stop_measure()) { // pendant une série de l'assistant : il passe à la suivante
                    speed_map::request_stop();
                }
            } else {
                start();
            }
        }
        update();
        return;
    }

    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

// ---- Réglages › Fonctions OneDrop3D ----

MI_SPEED_MAP::MI_SPEED_MAP()
    : MenuLink(N_("Critical speeds\nSpeeds that make the printer vibrate"), &img::wizard_16x16) {}

void MI_SPEED_MAP::click(IWindowMenu &) {
    open_screen<ScreenSpeedMap>();
}

} // namespace od3d
