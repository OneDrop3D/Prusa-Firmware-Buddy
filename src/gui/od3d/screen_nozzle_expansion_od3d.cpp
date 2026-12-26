/// @file
#include "screen_nozzle_expansion_od3d.hpp"
#include "confirm_od3d.hpp"
#include "screen_calib_assistant_od3d.hpp" // confirm_stop_measure
#include "menu_items_od3d.hpp"
#include "menu_od3d.hpp"
#include "thumbnail_od3d.hpp" // draw_pixels
#include "widgets_od3d.hpp" // scratch_as

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <feature/nozzle_thermal_compensation/nozzle_thermal_compensation.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <MItem_tools.hpp> // gui_try_gcode_with_msg

namespace od3d {

namespace ne = nozzle_expansion;
namespace comp = buddy::nozzle_thermal_compensation;

const char *nozzle_expansion_result_text(nozzle_expansion::Status status) {
    using ne::Status;
    switch (status) {
    case Status::idle:
    case Status::running:
        break;
    case Status::saved:
        // audit du 22/12, n° 37 : réglage coupé, le Z ne suit rien
        return comp::is_enabled() ? N_("Good: already applied.\nZ now follows this nozzle. The saved bed mesh is cleared.")
                                  : N_("Saved, but not used.\nTurn on \"Nozzle expansion\" in Settings. The saved bed mesh is cleared.");
    case Status::stopped:
        return N_("Measurement cancelled.");
    case Status::printing:
        return N_("Not while printing.");
    case Status::filament:
        return N_("The nozzle must be empty.\nUnload the filament, then start again.");
    case Status::heating:
        return N_("The nozzle or the bed did not heat up.\nNothing was changed. Start again.");
    case Status::homing:
        return N_("Homing failed.\nFree the head and the bed, then start again.");
    case Status::probing:
        return N_("Bed probing failed.\nClean the nozzle and the bed, start again.");
    case Status::spread:
        return N_("Not reliable: measure again.\nProbes too far apart: clean the nozzle tip and the bed first.");
    case Status::residual:
        return N_("Not reliable: measure again.\nUneven steps: start with the printer already warm.");
    case Status::slope:
        return N_("Not reliable: measure again.\nImpossible result: nothing was changed.");
    }
    return N_("Empty nozzle, clear bed. About 10 min.\nProbes the center from 170 to 260\xC2\xB0""C and back, and cleans the nozzle.");
}

namespace {

    /// DESIGN-2 : couleurs fixes, jamais l'accent : aller comme X, retour comme Y dans l'amortissement
    constexpr Color up_color = style::curve_blue;
    constexpr Color back_color = style::curve_green;
    constexpr float chart_t0 = expansion_t0, chart_t1 = expansion_t1; ///< axe des températures du graphique [°C]
    constexpr float at_c = 250.f; ///< écart montré à cette température (PETG, ABS)

    /// La pente en cache est celle de la buse montée au dernier palpage : relue à l'ouverture de l'écran et de la page des
    /// réglages (audit du 22/12, n° 107) ; pas pendant une impression, le Z changerait d'un coup
    void reread_slope() {
        if (!marlin_client::is_printing()) {
            comp::reload();
        }
    }

    bool rejected(ne::Status s) {
        return s == ne::Status::spread || s == ne::Status::residual || s == ne::Status::slope;
    }

    /// Paliers mesurés et leur droite (au moins deux températures)
    struct Points {
        std::array<float, ne::stages> t {}, z {};
        uint8_t n = 0;
        ne::Line line;
    };
    /// La dernière mesure a-t-elle encore un sens ? En cours, refusée (on en voit la raison) ou enregistrée pour la buse
    /// montée ; annulée, ratée ou d'une autre buse : le panneau dit la pente en service (audit du 22/12, n° 40)
    bool relevant() {
        const ne::Status s = ne::status();
        return ne::is_running() || rejected(s) || (s == ne::Status::saved && ne::last().key == comp::current_nozzle_key());
    }

    Points points() {
        Points p;
        const ne::Measurement &m = ne::last();
        p.n = relevant() ? std::min<uint8_t>(m.done, ne::stages) : 0;
        for (uint8_t i = 0; i < p.n; ++i) {
            p.t[i] = float(ne::temperatures[i]);
            p.z[i] = m.stage[i].z_mm;
        }
        p.line = ne::fit(std::span(p.t).first(p.n), std::span(p.z).first(p.n));
        return p;
    }

    /// Écart avec Prusa à 250 °C, buse palpée à la référence (170 °C) [µm]
    float delta_um(float slope_mm_per_c) {
        return (slope_mm_per_c - comp::prusa_slope_mm_per_c) * (at_c - comp::reference_temperature_c) * 1000.f;
    }

    /// Hauteur des droites par colonne (calculée une fois par dessin, dans le tampon partagé) ; -1 : hors du graphique
    using LineHeights = std::array<std::array<int8_t, expansion_chart().Width() + 1>, 2>;
    static_assert(expansion_chart().Height() <= INT8_MAX);

} // namespace

// ---- Graphique (fenêtre directe, dans le puits de la page) ----

ExpansionChart::ExpansionChart(window_t *parent, Rect16 rect)
    : window_t(parent, rect) {}

// style-debut: paliers et droites en fenêtre directe (le puits, sa légende et les températures sont dans la page)
void ExpansionChart::unconditionalDraw() {
    const Rect16 r = GetRect();
    const int w = r.Width(), h = r.Height();
    const Points p = points();

    // Droites : la mesurée, et celle de Prusa passant par elle (ou par le 1er palier) à 170 °C
    const float z_ref = p.line.valid ? p.line.slope * comp::reference_temperature_c + p.line.intercept : (p.n ? p.z[0] : 0.f);
    const auto prusa_z = [&](float t) { return z_ref + comp::prusa_slope_mm_per_c * (t - comp::reference_temperature_c); };
    float lo = std::min(prusa_z(chart_t0), prusa_z(chart_t1)), hi = std::max(prusa_z(chart_t0), prusa_z(chart_t1));
    for (uint8_t i = 0; i < p.n; ++i) {
        lo = std::min(lo, p.z[i]);
        hi = std::max(hi, p.z[i]);
    }
    if (p.line.valid) {
        for (const float t : { chart_t0, chart_t1 }) {
            lo = std::min(lo, p.line.slope * t + p.line.intercept);
            hi = std::max(hi, p.line.slope * t + p.line.intercept);
        }
    }
    const float margin = std::max(0.002f, (hi - lo) * 0.06f);
    lo -= margin;
    hi += margin;
    const auto row = [&](float z) { return std::isfinite(z) ? int(std::lround((z - lo) / (hi - lo) * float(h - 1))) : -1; };
    const auto col_t = [&](int x) { return chart_t0 + (chart_t1 - chart_t0) * float(x) / float(w - 1); };
    LineHeights &line_heights = scratch_as<LineHeights>();
    for (int x = 0; x <= w; ++x) {
        const float t = col_t(x);
        line_heights[0][x] = int8_t(p.line.valid ? std::clamp(row(p.line.slope * t + p.line.intercept), -1, h - 1) : -1);
        line_heights[1][x] = int8_t(p.n ? std::clamp(row(prusa_z(t)), -1, h - 1) : -1);
    }
    std::array<int16_t, ne::stages> px {}, py {};
    for (uint8_t i = 0; i < p.n; ++i) {
        px[i] = int16_t(std::lround((p.t[i] - chart_t0) / (chart_t1 - chart_t0) * float(w - 1)));
        py[i] = int16_t(row(p.z[i]));
    }

    draw_pixels(r, [&](int x, int y) {
        const int up = h - 1 - y;
        for (uint8_t i = 0; i < p.n; ++i) {
            if (std::abs(x - px[i]) <= 2 && std::abs(up - py[i]) <= 2) {
                return i < 3 ? up_color : back_color; // 170, 215, 260 à l'aller, puis le retour
            }
        }
        for (uint8_t k = 0; k < 2; ++k) {
            const int y0 = line_heights[k][x];
            const int y1 = line_heights[k][x + 1] < 0 ? y0 : line_heights[k][x + 1];
            if (y0 >= 0 && up >= std::min(y0, y1) && up <= std::max(y0, y1)) {
                return k == 0 ? style::text_strong : style::text_faint;
            }
        }
        return up == 0 ? style::line : style::thumb_back;
    });
}
// style-fin

// ---- Écran ----

ScreenNozzleExpansion::ScreenNozzleExpansion()
    : ui::PageScreen(true, ui::paint<ExpansionModel, draw_expansion>, &model, &model.chrome, style::page_area)
    , header(this, _("Nozzle expansion"), true)
    , action(this, foot_button(0, 0b101), tag_foot)
    , prusa_button(this, foot_button(2, 0b101), tag_foot + 2)
    , chart(this, expansion_chart())
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant la mesure
    reread_slope();
    model.foot.lines = expansion_lines;
    model.foot.buttons[2] = { .label = ui::tr(N_("Prusa value")), .icon = &img::arrow_left_16x16, .look = ui::Look::outline };
    model.slope = { .label = ui::raw(title_buf.data()), .value = ui::raw(slope_buf.data()), .sub = ui::raw(prusa_buf.data()), .big = true };
    model.at_250 = ui::raw(at_250_buf.data());
    model.spread = ui::raw(spread_buf.data());
    chart.set_visible(false); // jusqu'au premier palier : le puits dit à quoi sert la mesure
    update();
    action.SetFocus();
}

void ScreenNozzleExpansion::show_values() {
    const Points p = points();
    const ne::Measurement &m = ne::last();
    const ne::Status s = ne::status();

    // En direct ou après une mesure : sa pente ; sinon celle qu'utilise la compensation
    const bool measured = p.line.valid;
    const float slope = measured ? p.line.slope : comp::slope_mm_per_c();
    const bool prusa_in_use = !measured && slope == comp::prusa_slope_mm_per_c;
    (measured ? _("Measured") : (prusa_in_use ? _("Prusa value") : _("Saved"))).copyToRAM(title_buf.data(), title_buf.size());
    snprintf(slope_buf.data(), slope_buf.size(), "%.3f \xC2\xB5m/\xC2\xB0""C", static_cast<double>(slope * 1000.f));
    model.slope.tone = rejected(s) && m.done == ne::stages ? style::Tone::warning : style::Tone::neutral;
    // La valeur de Prusa seule en service : ni elle une 2e fois, ni son écart avec elle-même
    char format[32];
    prusa_buf[0] = at_250_buf[0] = '\0';
    if (!prusa_in_use) {
        snprintf(prusa_buf.data(), prusa_buf.size(), "Prusa %.3f \xC2\xB5m/\xC2\xB0""C", static_cast<double>(comp::prusa_slope_mm_per_c * 1000.f));
        // CALIB-22 : 17 caractères dans le panneau
        _("250\xC2\xB0""C: %+.1f \xC2\xB5m").copyToRAM(format, sizeof(format));
        snprintf(at_250_buf.data(), at_250_buf.size(), format, static_cast<double>(delta_um(slope)));
    }

    spread_buf[0] = '\0';
    if (p.n == ne::stages && std::isfinite(m.outcome.hysteresis_mm)) {
        // Refusée pour la dispersion : celle-ci ; sinon l'écart entre l'aller et le retour
        const bool spread = s == ne::Status::spread;
        (spread ? _("Spread %.1f \xC2\xB5m") : _("Up/back %.1f \xC2\xB5m")).copyToRAM(format, sizeof(format)); // CALIB-22 : 17 caractères
        snprintf(spread_buf.data(), spread_buf.size(), format, static_cast<double>((spread ? m.outcome.spread_mm : m.outcome.hysteresis_mm) * 1000.f));
    }
    mark(expansion_panel());
    if (const bool curve = p.n > 0; curve != model.curve) {
        model.curve = curve;
        chart.set_visible(curve);
        mark(expansion_well());
    }
}

void ScreenNozzleExpansion::show_info() {
    StringViewUtf8Parameters<32> params;
    if (shown_pending) {
        show_note(*this, model.foot, note_text, _("Starting..."), style::Tone::neutral, true);
        return;
    }
    if (shown_running) {
        const uint8_t i = ne::current_stage();
        const int t = ne::temperatures[i % ne::stages];
        const int left = minutes_to_go(calib_registry::entry(calib_registry::Test::nozzle_expansion).minutes, shown_progress);
        string_view_utf8 text;
        switch (ne::phase()) {
        case ne::Phase::bed:
            text = _("Bed to 60\xC2\xB0"
                     "C, homing, nozzle cleaning\n%d%%, about %d min left")
                       .formatted(params, int(shown_progress), left);
            break;
        case ne::Phase::heating:
            text = _("%d/%d: nozzle to %d\xC2\xB0"
                     "C, waiting until steady\n%d%%, about %d min left")
                       .formatted(params, i + 1, int(ne::stages), t, int(shown_progress), left);
            break;
        case ne::Phase::probing:
            text = _("%d/%d: probing at %d\xC2\xB0"
                     "C\n%d%%, about %d min left")
                       .formatted(params, i + 1, int(ne::stages), t, int(shown_progress), left);
            break;
        }
        show_note(*this, model.foot, note_text, text, style::Tone::neutral, true, int8_t(shown_progress));
        return;
    }
    if (shown_other) {
        show_note(*this, model.foot, note_text, _("Another measurement is running."));
        return;
    }
    using ne::Status;
    // « Enregistrée pour cette buse » : pas pour une autre, montée depuis (audit du 22/12, n° 40)
    const Status status = shown_status == Status::saved && !relevant() ? Status::idle : shown_status;
    style::Tone tone = style::Tone::neutral;
    switch (status) {
    case Status::saved:
        tone = comp::is_enabled() ? style::Tone::ok : style::Tone::warning; // réglage coupé : un geste reste à faire
        break;
    case Status::printing:
    case Status::filament:
    case Status::spread:
    case Status::residual:
    case Status::slope:
        tone = style::Tone::warning;
        break;
    case Status::heating:
    case Status::homing:
    case Status::probing:
        tone = style::Tone::danger;
        break;
    default:
        break;
    }
    show_note(*this, model.foot, note_text, _(nozzle_expansion_result_text(status)), tone);
}

void ScreenNozzleExpansion::update() {
    const bool now_running = ne::is_running();
    if (pending && (now_running || ne::run_count() != runs_at_request)) {
        pending = false;
    }
    const ne::Status s = ne::status();
    const uint8_t progress = ne::progress_percent();
    const uint16_t revision = ne::revision();
    const float slope = comp::slope_mm_per_c();

    const bool new_revision = revision != shown_revision; // aussi d'une phase à l'autre (plateau, chauffe, palpage)
    if (new_revision || slope != shown_slope) {
        shown_revision = revision;
        shown_slope = slope;
        show_values();
        chart.Invalidate();
    }

    // La fin d'une mesure change ce qui a un sens (n° 40) sans changer la révision ni la pente
    if (now_running != shown_running) {
        show_values();
        chart.Invalidate();
    }

    const bool other = measure_running();
    if (new_revision || other != shown_other || now_running != shown_running || pending != shown_pending || s != shown_status || progress != shown_progress) {
        shown_other = other;
        shown_running = now_running;
        shown_pending = pending;
        shown_status = s;
        shown_progress = progress;
        show_info();
    }

    const bool busy = now_running || pending;
    const bool idle = !now_running && !pending && !marlin_client::is_printing();
    show_action(*this, model.foot, action, busy, busy || (!marlin_client::is_printing() && !calibration_assistant_active() && !other), N_("Start"), &img::print_16x16); // ECR-2 : accéléromètre peut-être sur la buse
    enable_button(*this, model.foot, prusa_button, 2, idle && slope != comp::prusa_slope_mm_per_c, why_off(busy, ui::why::prusa_already));
    spin_note(*this, model.chrome, model.foot);
}

void ScreenNozzleExpansion::start() {
    if (!may_start_measure()) {
        return;
    }
    if (!confirm(comp::is_enabled() ? _("Start the measurement?\nUnload the filament and clear the bed first. The nozzle touches the bed center, up to 260°C (about 10 min).")
                                    : _("Start the measurement?\n\"Nozzle expansion\" is off: Z will not follow the result. Unload the filament and clear the bed first. Up to 260°C, about 10 min."),
            style::Tone::neutral, ui::tr(N_("Start")), ui::tr(N_("Not now")))) {
        return;
    }
    const uint16_t before = ne::run_count();
    if (marlin_client::gcode_try("M2003") == marlin_client::GcodeTryResult::Submitted) {
        runs_at_request = before;
        pending = true;
    }
}

void ScreenNozzleExpansion::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::CHILD_CLICK: {
        const uint8_t tag = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        if (tag == tag_foot) {
            // Le clic fait ce que dit le libellé affiché : « Annuler » devenu « Lancer » sous le doigt à la fin d'une mesure ne relance rien
            if (model.foot.buttons[0].look == ui::Look::outline) {
                if ((ne::is_running() || pending) && confirm_stop_measure()) { // pendant une série de l'assistant : il passe à la suivante
                    ne::request_stop();
                }
            } else {
                start();
            }
        } else if (tag == tag_foot + 2) {
            // CALIB-25 : la mesure (~10 min) et le maillage gardé sont perdus : la question d'abord, « Non » d'office
            if (confirm(_("Go back to Prusa's value?\nThe measured expansion and the saved bed measurement will be lost."), style::Tone::danger, ui::tr(N_("Prusa value")), ui::tr(N_("Keep the measurement")))) {
                gui_try_gcode_with_msg("M2003 R");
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

// ---- Réglages › Fonctions OneDrop3D › Température de la buse ----

MI_NOZZLE_EXPANSION::MI_NOZZLE_EXPANSION()
    : IWindowMenuItem(_("Measure the expansion\nProbes the bed from 170 to 260°C"), &img::wizard_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {
    reread_slope(); // cette ligne est construite à l'ouverture de la page « Température de la buse »
}

void MI_NOZZLE_EXPANSION::click(IWindowMenu &) {
    open_screen<ScreenNozzleExpansion>();
}

} // namespace od3d
