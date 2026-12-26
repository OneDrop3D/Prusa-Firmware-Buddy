/// @file
#include "screen_damping_od3d.hpp"
#include "confirm_od3d.hpp"
#include "screen_calib_assistant_od3d.hpp" // confirm_stop_measure
#include "accelerometer_guide_od3d.hpp"
#include <option/has_attachable_accelerometer.h>
#include "menu_items_od3d.hpp"
#include "menu_od3d.hpp"
#include "thumbnail_od3d.hpp" // draw_pixels
#include "widgets_od3d.hpp" // scratch_as

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <common/marlin_vars.hpp>
#include <config_store/store_instance.hpp>
#include <feature/od3d/calib_registry_od3d.hpp> // durée de la mesure
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <Marlin/src/feature/input_shaper/input_shaper_config.hpp>
#include <MItem_tools.hpp> // gui_try_gcode_with_msg

namespace od3d {

namespace {

    /// DESIGN-2 : des couleurs fixes et distinctes, jamais l'accent (proche du bleu dans 7 thèmes) ; les mêmes que la page
    Color curve_colors(size_t i) { return i == 0 ? style::curve_blue : style::curve_green; }

    constexpr AxisEnum axis_of(uint8_t a) {
        return a == 0 ? X_AXIS : Y_AXIS;
    }

    float current_zeta(uint8_t a) {
        return config_store().get_input_shaper_axis_config(axis_of(a)).damping_ratio;
    }

    float prusa_zeta(uint8_t a) {
        return input_shaper::axis_defaults[axis_of(a)].damping_ratio;
    }

    bool differs(float a, float b) {
        return std::fabs(a - b) > 0.0005f; // l'écran montre 3 décimales
    }

    /// Un axe au pic net ; un axe dont la valeur mesurée peut être appliquée
    bool any_found() {
        return std::ranges::any_of(damping::last().results, &damping::Resonance::found);
    }

    bool any_applicable() {
        return std::ranges::any_of(damping::last().results, damping::applicable);
    }

    /// Une valeur mesurée, valable et pas encore en service
    bool can_apply() {
        for (uint8_t a = 0; a < damping::axis_count; ++a) {
            const damping::Resonance &res = damping::last().results[a];
            if (damping::applicable(res) && differs(res.zeta, current_zeta(a))) {
                return true;
            }
        }
        return false;
    }

    /// Hauteur de chaque courbe par colonne, calculée une fois par dessin dans le tampon partagé
    using CurveHeights = std::array<std::array<int8_t, damping_curves().Width() + 1>, damping::axis_count>;
    static_assert(damping_curves().Height() <= INT8_MAX);

} // namespace

// ---- Courbes (fenêtre directe, dans le puits de la page) ----

DampingCurves::DampingCurves(window_t *parent, Rect16 rect, Source source)
    : window_t(parent, rect)
    , source(source) {}

// style-debut: courbes de résonance en fenêtre directe (le puits, son titre et sa légende sont dans la page)
void DampingCurves::unconditionalDraw() {
    const Rect16 r = GetRect();
    const int w = r.Width(), h = r.Height();

    // Chaque courbe à sa propre échelle : c'est la largeur du pic qui compte, pas sa hauteur
    CurveHeights &curve_heights = scratch_as<CurveHeights>();
    for (uint8_t a = 0; a < damping::axis_count; ++a) {
        const Curve curve = source(a);
        float scale = 0.f;
        for (const float v : curve.values.first(std::min(curve.valid, curve.values.size()))) {
            if (std::isfinite(v)) {
                scale = std::max(scale, v);
            }
        }
        scale *= 1.08f;
        for (int x = 0; x <= w; ++x) {
            curve_heights[a][x] = int8_t(damping::curve_height(curve.values, curve.valid, x, w, h, scale));
        }
    }

    draw_pixels(r, [&](int x, int y) {
        const int up = h - 1 - y;
        for (uint8_t a = 0; a < damping::axis_count; ++a) {
            const int y0 = curve_heights[a][x];
            if (y0 < 0) {
                continue;
            }
            const int y1 = curve_heights[a][x + 1] < 0 ? y0 : curve_heights[a][x + 1];
            if (up >= std::min(y0, y1) && up <= std::max(y0, y1) + 1) {
                return curve_colors(a);
            }
        }
        return up == 0 ? style::line : style::thumb_back;
    });
}
// style-fin

// ---- Écran ----

ScreenDamping::ScreenDamping()
    : ui::PageScreen(true, ui::paint<DampingModel, draw_damping>, &model, &model.chrome, style::page_area)
    , header(this, _("Axis damping"), true)
    , action(this, foot_button(0), tag_foot)
    , apply_button(this, foot_button(1), tag_foot + 1)
    , prusa_button(this, foot_button(2), tag_foot + 2)
    , curves(this, damping_curves(), [](uint8_t a) -> DampingCurves::Curve { return { damping::last().psd[a], damping::last().points[a] }; })
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant la mesure
    model.foot.lines = damping_lines;
    model.foot.next = 1; // mesuré : « Appliquer » devient l'action principale
    model.foot.buttons[1] = { .label = ui::tr(N_("Apply")), .icon = &img::ok_16x16 };
    model.foot.buttons[2] = { .label = ui::tr(N_("Prusa value")), .icon = &img::arrow_left_16x16, .look = ui::Look::outline };
    for (uint8_t a = 0; a < damping::axis_count; ++a) {
        model.axes[a] = { .label = ui::raw(label_buf[a].data()), .value = ui::raw(value_buf[a].data()), .sub = ui::raw(sub_buf[a].data()), .big = true };
    }
    snprintf(range_buf.data(), range_buf.size(), "%d-%d Hz", int(damping::sweep_start_hz), int(damping::sweep_end_hz));
    model.range = ui::raw(range_buf.data());
    update(); // warned_accelerometer vaut true : aucun dialogue depuis le constructeur (Screens::Get() y est nul)
    action.SetFocus();
}

void ScreenDamping::show_values() {
    const damping::Measurement &m = damping::last();
    for (uint8_t a = 0; a < damping::axis_count; ++a) {
        const damping::Resonance &res = m.results[a];
        (a == 0 ? _("X axis") : _("Y axis")).copyToRAM(label_buf[a].data(), label_buf[a].size());
        sub_buf[a][0] = '\0';
        if (res.found) {
            const size_t n = strlen(label_buf[a].data());
            snprintf(label_buf[a].data() + n, label_buf[a].size() - n, " \xC2\xB7 %.1f Hz", static_cast<double>(res.frequency));
            // TRADA-30 : la valeur seule, le titre dit « Amortissement » (ni zeta, ni Q, ni -3 dB à l'écran)
            snprintf(value_buf[a].data(), value_buf[a].size(), "%.3f", static_cast<double>(res.zeta));
        } else {
            _("Not measured").copyToRAM(value_buf[a].data(), value_buf[a].size());
        }
        // L'avis en mots sous le chiffre : la couleur seule le disait
        if (m.points[a] == damping::sweep_points) {
            (!res.found ? _("weak peak") : damping::applicable(res) ? _("passes")
                                                                    : _("outside the limits"))
                .copyToRAM(sub_buf[a].data(), sub_buf[a].size());
        }
        // Valable : texte fort ; pic trouvé mais pas applicable : jaune ; rien : éteint
        model.axes[a].tone = res.found && !damping::applicable(res) ? style::Tone::warning : style::Tone::neutral;
        model.measured[a] = res.found;
    }
    mark(damping_values());
}

void ScreenDamping::show_info() {
    using damping::Status;
    StringViewUtf8Parameters<32> params;
    if (shown_pending) {
        show_note(*this, model.foot, note_text, _("Starting..."), style::Tone::neutral, true);
        return;
    }
    if (shown_running) {
        show_note(*this, model.foot, note_text,
            shown_calibrating ? _("Calibrating accelerometer... %d%%").formatted(params, int(shown_progress))
                              : _("Measuring %c axis\n%d%%, about %d min left").formatted(params, shown_axis == 0 ? 'X' : 'Y', int(shown_progress), minutes_to_go(calib_registry::entry(calib_registry::Test::damping).minutes, shown_progress)),
            style::Tone::neutral, true, int8_t(shown_progress));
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
        // Rien d'applicable : la note dit pourquoi, en jaune (audit du 22/12, n° 44)
        if (!any_applicable()) {
            show_note(*this, model.foot, note_text,
                any_found() ? _("Outside 0.05 to 0.15: nothing to apply.\nCheck the accelerometer, then start again.")
                            : _("No clear peak: nothing to apply.\nCheck the accelerometer, then start again."),
                style::Tone::warning);
            break;
        }
        char x[8], y[8], prusa[8]; // recopiés dans params
        snprintf(x, sizeof(x), "%.3f", static_cast<double>(current_zeta(0)));
        snprintf(y, sizeof(y), "%.3f", static_cast<double>(current_zeta(1)));
        snprintf(prusa, sizeof(prusa), "%.3f", static_cast<double>(prusa_zeta(0)));
        show_note(*this, model.foot, note_text,
            (can_apply() ? _("Good: press Apply to use it.\nIn use now: X %s, Y %s (Prusa %s).") : _("Good: already applied.\nIn use now: X %s, Y %s (Prusa %s).")).formatted(params, x, y, prusa), style::Tone::ok);
        break;
    }
    case Status::stopped:
        show_note(*this, model.foot, note_text, _("Measurement cancelled."));
        break;
    case Status::printing:
        show_note(*this, model.foot, note_text, _("Not while printing."), style::Tone::warning);
        break;
    case Status::hot_nozzle:
        show_note(*this, model.foot, note_text, _("Nozzle too hot.\nWait until it is below 50°C, then start again."), style::Tone::warning);
        break;
    case Status::no_accelerometer:
        show_note(*this, model.foot, note_text, _("Accelerometer not responding.\nCheck its cable and its mount, then start again."), style::Tone::danger);
        break;
    case Status::failed:
        show_note(*this, model.foot, note_text, _("Measurement failed.\nCheck the accelerometer, then start again."), style::Tone::danger);
        break;
    case Status::no_dock:
        show_note(*this, model.foot, note_text, _("Please calibrate the docks first."), style::Tone::warning); // texte de Prusa (INDX)
        break;
    }
}

void ScreenDamping::update() {
    const bool now_running = damping::is_running();
    if (pending && (now_running || damping::run_count() != runs_at_request)) {
        pending = false;
    }
    const damping::Status s = damping::status();
    const uint8_t axis = damping::current_axis();
    const uint8_t progress = damping::progress_percent();
    const bool calibrating = damping::calibrating();
    const uint16_t revision = damping::revision();

    if (revision != shown_revision) {
        shown_revision = revision;
        show_values();
        model.curve = std::ranges::any_of(damping::last().points, [](auto n) { return n > 0; });
        curves.set_visible(model.curve);
        curves.Invalidate();
        mark(damping_well());
    }

    const char *homing = now_running || pending ? nullptr : accelerometer_homing_text();
    if (now_running != shown_running || pending != shown_pending || s != shown_status || axis != shown_axis || progress != shown_progress || calibrating != shown_calibrating || homing != shown_homing) {
        if (shown_running && !now_running) {
            accelerometer_reminder();
        }
        shown_running = now_running;
        shown_pending = pending;
        shown_status = s;
        shown_axis = axis;
        shown_homing = homing;
        shown_progress = progress;
        shown_calibrating = calibrating;
        show_info();
    }

    if (started_here && !now_running && !pending) {
        started_here = false;
        if (s == damping::Status::done && !marlin_client::is_printing() && can_apply()) {
            apply(true); // la note dit « déjà appliqué »
        }
    }

    const bool busy = now_running || pending;
    const bool can_edit = !now_running && !pending && !marlin_client::is_printing();
    bool can_restore = false;
    for (uint8_t a = 0; a < damping::axis_count; ++a) {
        can_restore |= differs(current_zeta(a), prusa_zeta(a));
    }
    show_action(*this, model.foot, action, busy, busy || (!marlin_client::is_printing() && !measure_running() && !calibration_assistant_active()), N_("Start"), &img::print_16x16);
    const char *no_apply = !any_found() ? ui::why::not_measured : !any_applicable() ? ui::why::damping_range : ui::why::nothing_new;
    const uint8_t was_enabled = model.foot.enabled;
    enable_button(*this, model.foot, apply_button, 1, can_edit && can_apply(), why_off(busy, no_apply));
    if ((was_enabled ^ model.foot.enabled) & 2u) {
        mark(foot_button(0)); // « Démarrer » rend ou reprend l'aspect de l'action principale (foot.next)
    }
    enable_button(*this, model.foot, prusa_button, 2, can_edit && can_restore, why_off(busy, ui::why::prusa_already));
    spin_note(*this, model.chrome, model.foot);

    // ACC-1 (une fois par mesure) : refusée sans bouger, l'accéléromètre ne répond pas
    if (!now_running && !pending && s == damping::Status::no_accelerometer && !warned_accelerometer && !HasDialog()) {
        warned_accelerometer = true;
        if (ask_accelerometer_retry()) {
            start();
        }
    }
}

void ScreenDamping::start() {
    if (!may_start_measure(damping::max_nozzle_temperature)) {
        return;
    }
    if (!accelerometer_homed_or_home()) {
        return; // origine d'abord, accéléromètre pas encore fixé : l'écran demande ensuite de le fixer
    }
    // ACC-1 : M1997 vérifie l'accéléromètre avant tout mouvement ; s'il ne répond pas, update() guide l'utilisateur
    const uint16_t before = damping::run_count();
    if (marlin_client::gcode_try("M1997") == marlin_client::GcodeTryResult::Submitted) {
        accelerometer_asked(); // n° 30 : son retrait est demandé avant toute chauffe, même hors de l'assistant
        runs_at_request = before;
        pending = started_here = true;
        warned_accelerometer = false;
    }
}

void ScreenDamping::apply(bool measured) {
    const damping::Measurement &m = damping::last();
    for (uint8_t a = 0; a < damping::axis_count; ++a) {
        if (measured && !damping::applicable(m.results[a])) {
            continue; // cet axe garde sa valeur
        }
        auto config = config_store().get_input_shaper_axis_config(axis_of(a));
        config.damping_ratio = measured ? m.results[a].zeta : prusa_zeta(a);
        config_store().set_input_shaper_axis_config(axis_of(a), config);
    }
    // Comme le menu input shaper de Prusa : l'input shaper relit sa configuration
    gui_try_gcode_with_msg("M9200");
    show_info();
}

void ScreenDamping::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::CHILD_CLICK: {
        const uint8_t tag = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        if (tag == tag_foot) {
            // Le clic fait ce que dit le libellé affiché : « Annuler » devenu « Lancer » sous le doigt à la fin d'une mesure ne relance rien
            if (model.foot.buttons[0].look == ui::Look::outline) {
                if ((damping::is_running() || pending) && confirm_stop_measure()) { // pendant une série de l'assistant : il passe à la suivante
                    damping::request_stop();
                }
            } else {
                start();
            }
        } else if (tag == tag_foot + 1) {
            apply(true);
        } else if (tag == tag_foot + 2) {
            // CAL-5 : la mesure (4 min, accéléromètre à fixer) peut être perdue : la question d'abord, « Non » d'office.
            // Elle reste en mémoire jusqu'à l'arrêt : « ne sert plus », pas « oubliée » (audit du 22/12, n° 115)
            if (confirm(_("Go back to Prusa's value?\nThe measured damping will no longer be used."), style::Tone::danger, ui::tr(N_("Prusa value")), ui::tr(N_("Keep the measurement")))) {
                apply(false);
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

MI_DAMPING::MI_DAMPING()
    : IWindowMenuItem(_("Axis damping\nInput shaper damping, measured"), &img::wizard_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_DAMPING::click(IWindowMenu &) {
    open_screen<ScreenDamping>();
}

} // namespace od3d
