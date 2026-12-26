/// @file
#include "screen_fan_response_od3d.hpp"
#include "screen_calib_assistant_od3d.hpp" // confirm_stop_measure
#include "menu_items_od3d.hpp"
#include "menu_od3d.hpp"
#include "thumbnail_od3d.hpp" // draw_pixels
#include "widgets_od3d.hpp" // scratch_as

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <feature/od3d/calib_assistant_od3d.hpp>
#include <feature/od3d/lookahead_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <option/has_input_shaper_calibration.h>
#include <option/has_indx.h>
#include <option/has_manual_belt_tuning.h>
#include <window_msgbox.hpp>
#if HAS_INPUT_SHAPER_CALIBRATION() && HAS_MANUAL_BELT_TUNING()
    #include <feature/od3d/vibration_od3d.hpp>
#endif

namespace od3d {

namespace {

    /// M2001 V : les vibrations des ventilateurs (~1 min) suivent le temps de montée dans la même commande ; l'écran
    /// reste occupé jusqu'à leur fin (ECR-4)
    bool vibration_running() {
#if HAS_INPUT_SHAPER_CALIBRATION() && HAS_MANUAL_BELT_TUNING()
        return fan_vibration::is_running();
#else
        return false;
#endif
    }

    /// Arrête la partie de M2001 qui tourne (un arrêt donné à l'autre resterait pour sa prochaine mesure)
    void stop_running() {
#if HAS_INPUT_SHAPER_CALIBRATION() && HAS_MANUAL_BELT_TUNING()
        if (fan_vibration::is_running()) {
            fan_vibration::request_stop();
            return;
        }
#endif
        fan_response::request_stop();
    }

    /// Part du temps de montée dans M2001 V (~8 s sur ~70 s) ; INDX : pas de temps de montée (IC-7)
    constexpr unsigned rise_share = HAS_INDX() ? 0 : 12;

    /// Créneaux d'une mesure complète : l'axe des temps de la courbe
    constexpr size_t plot_bins = (fan_response::baseline_ms + fan_response::high_ms) / 50;
    static_assert(plot_bins <= fan_response::max_bins);

    /// Hauteur de la courbe par colonne (-1 : pas encore mesuré), calculée une fois par dessin dans le tampon partagé
    using CurveHeights = std::array<int8_t, fan_curve().Width()>;
    static_assert(fan_curve().Height() <= INT8_MAX);

    /// « 0.7 s », ou « Arrêt » pour une avance nulle (comme Prusa)
    void lead_text(uint8_t ds, char *out, size_t size) {
        if (ds == 0) {
            _("Off").copyToRAM(out, size);
        } else {
            snprintf(out, size, "%u.%u s", unsigned(ds / 10), unsigned(ds % 10));
        }
    }

    bool measured() {
        return !fan_response::is_running() && fan_response::status() == fan_response::Status::done;
    }

} // namespace

// ---- Courbe (fenêtre directe, dans le puits de la page) ----

FanResponseCurve::FanResponseCurve(window_t *parent, Rect16 rect)
    : window_t(parent, rect) {}

// style-debut: courbe du régime en fenêtre directe (le puits, son titre et sa légende sont dans la page)
void FanResponseCurve::unconditionalDraw() {
    const Rect16 r = GetRect();
    const int w = r.Width(), h = r.Height();
    const auto &edges = fan_response::edges();
    const size_t bins = std::min<size_t>(fan_response::bins(), plot_bins);
    const fan_response::Result &res = fan_response::result();

    // Échelle : le plus haut créneau, ou le maximum de Prusa (6 850 tr/min) tant que rien ne tourne
    float top = 0.f;
    for (size_t i = 0; i < bins; ++i) {
        top = std::max(top, float(edges[i]));
    }
    top = std::max(top, 6850.f / lookahead::fan_rpm(1.f)) * 1.1f;
    CurveHeights &curve_heights = scratch_as<CurveHeights>();
    for (int x = 0; x < w; ++x) {
        const size_t i = size_t(x) * plot_bins / size_t(w);
        curve_heights[x] = i < bins ? int8_t(std::lround(float(edges[i]) / top * float(h - 1))) : int8_t(-1);
    }
    const int command_x = res.command_s >= 0.f ? int(res.command_s / (plot_bins * lookahead::fan_bin_s) * w) : -1;
    const int threshold_y = measured() ? int(std::lround(0.9f * res.rise.rpm / lookahead::fan_rpm(1.f) / top * float(h - 1))) : -1;

    draw_pixels(r, [&](int x, int y) {
        const int up = h - 1 - y;
        if (up == threshold_y) {
            return style::warning; // 90 % du régime final : trait plein, de la couleur de sa légende
        }
        if (curve_heights[x] >= 0 && up <= curve_heights[x]) {
            return style::curve_blue; // DESIGN-2 : fixe, jamais l'accent (le seuil jaune se perdait sur lui dans 8 thèmes)
        }
        if (x == command_x) {
            return style::text_faint; // commande 0 → 100 %
        }
        return up == 0 ? style::line : style::thumb_back;
    });
}
// style-fin

uint8_t fan_measure_percent(bool vibrations_follow) {
#if HAS_INPUT_SHAPER_CALIBRATION() && HAS_MANUAL_BELT_TUNING()
    if (fan_vibration::is_running()) {
        return uint8_t(rise_share + std::min<unsigned>(fan_vibration::progress_percent(), 100) * (100 - rise_share) / 100);
    }
#endif
    const unsigned rise = std::min<unsigned>(fan_response::progress_percent(), 100);
    return uint8_t(vibrations_follow ? rise * rise_share / 100 : rise);
}

// ---- Écran ----

ScreenFanResponse::ScreenFanResponse()
    : ui::PageScreen(true, ui::paint<FanModel, draw_fan>, &model, &model.chrome, style::page_area)
    , header(this, _("Print fan response"), true)
    , action(this, foot_button(0, 0b001), tag_foot)
    , curve(this, fan_curve())
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant la mesure
    model.foot.lines = fan_lines;
    model.rise = ui::raw(rise_buf.data());
    model.lead = ui::raw(lead_buf.data());
    model.rpm = ui::raw(rpm_buf.data());
    model.range = ui::raw(range_buf.data());
    snprintf(range_buf.data(), range_buf.size(), "0-%.0f s", static_cast<double>(plot_bins * lookahead::fan_bin_s));
    update();
    action.SetFocus();
}

void ScreenFanResponse::show_values() {
    const fan_response::Result &res = fan_response::result();
    if (measured()) {
        snprintf(rise_buf.data(), rise_buf.size(), "%.2f s", static_cast<double>(res.rise.rise_s));
        StringViewUtf8Parameters<8> params;
        _("%d RPM").formatted(params, int(std::lround(res.rise.rpm))).copyToRAM(rpm_buf);
    } else {
        _("Not measured").copyToRAM(rise_buf.data(), rise_buf.size());
        rpm_buf[0] = '\0';
    }
    lead_text(lookahead::fan_lead_ds(), lead_buf.data(), lead_buf.size());
    mark(fan_values());
}

void ScreenFanResponse::show_info() {
    using fan_response::Status;
    StringViewUtf8Parameters<24> params;
    if (shown_pending) {
        show_note(*this, model.foot, note_text, _("Starting..."), style::Tone::neutral, true);
        return;
    }
    if (shown_running) {
        // CALIB-17 : M2001 V mesure ensuite les vibrations de tous les ventilateurs
        const string_view_utf8 text = vibration_running() ? _("Measuring the fan vibrations... %d%%").formatted(params, int(shown_progress))
                                                         : _("Measuring the print fan... %d%%").formatted(params, int(shown_progress));
        show_note(*this, model.foot, note_text, text, style::Tone::neutral, true, int8_t(shown_progress));
        return;
    }
    switch (shown_status) {
    case Status::idle:
    case Status::running:
        show_note(*this, model.foot, note_text, _("Runs the print fan at full speed for about 8 s, without heating.\nThen sets the fan lead."));
        break;
    case Status::done: {
        char before[12];
        lead_text(fan_response::result().lead_before_ds, before, sizeof(before));
        show_note(*this, model.foot, note_text, _("Good: already applied.\nFan lead: from %s to %s.").formatted(params, before, lead_buf.data()), style::Tone::ok);
        break;
    }
    case Status::stopped:
        show_note(*this, model.foot, note_text, _("Measurement cancelled."));
        break;
    case Status::printing:
        show_note(*this, model.foot, note_text, _("Not while printing."), style::Tone::warning);
        break;
    case Status::no_signal:
        show_note(*this, model.foot, note_text, _("No fan speed read: fan lead unchanged.\nCheck that the fan turns, then start again."), style::Tone::danger);
        break;
    case Status::hot_nozzle:
        show_note(*this, model.foot, note_text, _("Nozzle too hot.\nWait until it is below 50°C, then start again."), style::Tone::warning);
        break;
    }
}

void ScreenFanResponse::update() {
    const bool now_running = fan_response::is_running() || vibration_running();
    if (pending && (now_running || fan_response::run_count() != runs_at_request)) {
        pending = false;
    }
    const fan_response::Status s = fan_response::status();
    // CALIB-17 : la série lance M2001 V, les vibrations suivent si l'accéléromètre est déclaré ; un seul avancement
#if HAS_INPUT_SHAPER_CALIBRATION() && HAS_MANUAL_BELT_TUNING()
    const bool follow = calibration_series_running() && calib_assistant::accelerometer() == calib_registry::Accelerometer::yes;
#else
    const bool follow = false; // pas d'assistant ni de vibrations
#endif
    const uint8_t progress = fan_measure_percent(follow);
    const uint8_t bins = fan_response::bins();

    if (bins != shown_bins || s != shown_status || now_running != shown_running) {
        shown_bins = bins;
        model.curve = bins > 0;
        curve.set_visible(model.curve);
        curve.Invalidate();
        mark(fan_well());
        show_values();
    }
    if (now_running != shown_running || pending != shown_pending || s != shown_status || progress != shown_progress) {
        shown_running = now_running;
        shown_pending = pending;
        shown_status = s;
        shown_progress = progress;
        show_info();
    }
    const bool busy = now_running || pending;
    show_action(*this, model.foot, action, busy, busy || (!marlin_client::is_printing() && !calibration_assistant_active()), N_("Start"), &img::print_16x16);
    spin_note(*this, model.chrome, model.foot);
}

void ScreenFanResponse::start() {
    if (!may_start_measure(fan_response::max_nozzle_temperature)) {
        return;
    }
    const uint16_t before = fan_response::run_count();
    if (marlin_client::gcode_try("M2001") == marlin_client::GcodeTryResult::Submitted) {
        runs_at_request = before;
        pending = true;
    }
}

void ScreenFanResponse::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::CHILD_CLICK: {
        const uint8_t tag = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        if (tag == tag_foot) {
            // Le clic fait ce que dit le libellé affiché : « Annuler » devenu « Lancer » sous le doigt à la fin d'une mesure ne relance rien
            if (model.foot.buttons[0].look == ui::Look::outline) {
                if ((fan_response::is_running() || vibration_running() || pending) && confirm_stop_measure()) { // pendant une série de l'assistant : il passe à la suivante
                    stop_running();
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

MI_FAN_RESPONSE::MI_FAN_RESPONSE()
    : IWindowMenuItem(_("Print fan response\nMeasured, sets the fan lead"), &img::fan_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_FAN_RESPONSE::click(IWindowMenu &) {
    open_screen<ScreenFanResponse>();
}

} // namespace od3d
