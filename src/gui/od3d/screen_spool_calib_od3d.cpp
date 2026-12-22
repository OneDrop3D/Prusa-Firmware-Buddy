/// @file
#include "screen_spool_calib_od3d.hpp"
#include "confirm_od3d.hpp"
#include "screen_calib_assistant_od3d.hpp" // confirm_stop_measure
#include "screen_pa_od3d.hpp"
#include "menu_od3d.hpp"
#include "accelerometer_guide_od3d.hpp" // show_note, spin_note

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <display.hpp>
#include <feature/od3d/pa_od3d.hpp>
#include <filament.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <window_msgbox.hpp>

namespace od3d {

namespace {

    using Tag = SpoolCalibModel::Tag;

    constexpr Color color_points = style::text_soft;
    constexpr Color color_result = style::curve_blue; ///< DESIGN-2 : fixe, jamais l'accent (proche du rouge du seuil dans 5 thèmes)
    constexpr Color color_threshold = style::danger;

    /// « 195° » ; « 180° ou moins » quand le plancher est atteint (on pourrait descendre plus bas)
    void format_temperature(char *buf, size_t size, const calib::Record &r) {
        if (!r.has_min_temperature()) {
            _("Not measured yet").copyToRAM(buf, size);
        } else {
            StringViewUtf8Parameters<4> params;
            ((r.flags & calib::Record::temperature_floor) ? _("%d° or less") : string_view_utf8::MakeCPUFLASH("%d\xC2\xB0")).formatted(params, int(r.min_temperature)).copyToRAM(buf, size);
        }
    }

    bool loaded(uint8_t slot) {
        return Slot::read(slot).loaded;
    }

} // namespace

void open_spool_calib(uint8_t slot) {
    Screens::Access()->Open(ScreenFactory::ScreenWithArg<ScreenSpoolCalib>(slot));
}

string_view_utf8 spool_calib_error_text(calib::Error e) {
    string_view_utf8 text;
    switch (e) {
    case calib::Error::printing:
        text = _("Not while printing.");
        break;
    case calib::Error::homing:
        text = _("Homing failed.");
        break;
    case calib::Error::no_room:
        text = _("No room for the test.");
        break;
    case calib::Error::heating:
        text = _("The nozzle or the bed did not heat up.");
        break;
    case calib::Error::leveling:
        text = _("Bed probing failed.");
        break;
    case calib::Error::stopped:
        text = _("Measurement cancelled.");
        break;
    case calib::Error::weak_signal:
        text = _("Force signal too weak: nothing saved.");
        break;
    case calib::Error::too_few_points:
        text = _("Too few steps: nothing saved.");
        break;
    case calib::Error::flexible:
        text = _("Flexible filament: not measured.");
        break;
    case calib::Error::not_loaded: // l'écran dit lui-même de charger la bobine ; le bilan de l'assistant, cette phrase
        text = _("Spool not loaded: nothing measured.");
        break;
    default:
        text = _("Invalid request.");
        break;
    }
    return text;
}

// ---- Courbe de force ----

SpoolCalibGraph::SpoolCalibGraph(window_t *parent, Rect16 rect, uint8_t slot)
    : window_t(parent, rect)
    , slot(slot) {}

void SpoolCalibGraph::unconditionalDraw() {
    // style-debut: dessin propre (courbe de force tracée par segments), fenêtre directe dans le puits de la page
    const Rect16 r = GetRect();
    display::fill_rect(r, style::thumb_back);
    const calib::LastRun &run = calib::last_run();
    const float sign = run.min_temp.sign;
    const size_t n = run.points;
    if (calib::is_running() || run.slot != slot || n < 2) {
        return; // caché sans courbe (ScreenSpoolCalib::show_values) ; une mesure en cours réécrit ses points
    }
    const float x_first = run.point[0].x, x_last = run.point[n - 1].x;

    // Zone de tracé : X des paliers dans l'ordre de la mesure (température décroissante), force de 0 au plus
    // fort (avec le seuil)
    const int16_t left = r.Left(), top = r.Top();
    const int16_t w = r.Width(), h = r.Height();
    float hi = 1.f;
    for (size_t i = 0; i < n; ++i) {
        hi = std::max(hi, sign * run.point[i].force_g);
    }
    const float threshold = run.max_ratio * run.min_temp.reference_g;
    if (run.min_temp.reference_g > 0) {
        hi = std::max(hi, threshold);
    }
    hi *= 1.1f;
    const float span = x_last - x_first;
    const auto x_of = [&](float v) {
        const float t = std::fabs(span) > 1e-3f ? (v - x_first) / span : 0.5f;
        return uint16_t(left + std::lround(std::clamp(t, 0.f, 1.f) * float(w - 1)));
    };
    const auto y_of = [&](float f) {
        const float t = std::clamp(f / hi, 0.f, 1.f);
        return uint16_t(top + h - 1 - std::lround(t * float(h - 1)));
    };
    display::fill_rect(Rect16(left, y_of(0.f), w, 1), style::line);

    // Seuil (rouge, trait plein)
    if (run.min_temp.reference_g > 0) {
        display::fill_rect(Rect16(left, y_of(threshold), w, 1), color_threshold);
    }

    // Résultat : trait vertical à la température retenue
    float result = NAN;
    if (run.min_temp.fit == calib::MinTempFit::found || run.min_temp.fit == calib::MinTempFit::floor_reached) {
        result = run.min_temp.temperature;
    }
    if (std::isfinite(result)) {
        display::fill_rect(Rect16(std::min<int>(x_of(result), left + w - 2), top, 2, h), color_result);
    }

    // Paliers mesurés : ligne et carrés
    for (size_t i = 0; i < n; ++i) {
        const point_ui16_t p { x_of(run.point[i].x), y_of(sign * run.point[i].force_g) };
        if (i > 0) {
            const point_ui16_t a { x_of(run.point[i - 1].x), y_of(sign * run.point[i - 1].force_g) };
            display::draw_line(a, p, color_points);
        }
        display::fill_rect(Rect16(int16_t(std::clamp<int>(p.x - 1, left, left + w - 3)), int16_t(std::clamp<int>(p.y - 1, top, top + h - 3)), 3, 3), color_points);
    }
    // style-fin
}

// ---- Écran ----

ScreenSpoolCalib::ScreenSpoolCalib(uint8_t slot)
    : ScreenSpoolCalib(slot, std::make_index_sequence<SpoolCalibModel::tag_count>()) {}

template <size_t... I>
ScreenSpoolCalib::ScreenSpoolCalib(uint8_t slot, std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<SpoolCalibModel, draw_spool_calib>, &model, &model.chrome, style::page_area)
    , slot(slot)
    , header(this, _("Min. temperature"), true)
    , zones { ui::Zone(this, spool_calib_page::button(I), I)... }
    , graph(this, spool_calib_page::curve, slot)
    , tabs(this, section_tab()) { // O1 : l'onglet d'où l'on vient (l'écran du PA, la pastille, l'assistant)
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant la mesure
    model.enabled.fill(true);
    shown = calib::status();
    shown_running = calib::is_running();
    shown_runs = calib::run_count();
    shown_other = measure_running();
    show_values();
    show_toggles();
    show_note();
    update();
    if (model.enabled[Tag::tag_temp]) {
        zones[Tag::tag_temp].SetFocus();
    } else if (window_t *first = GetFirstEnabledSubWin()) {
        first->SetFocus();
    }
}

void ScreenSpoolCalib::enable(uint8_t tag, bool on, const char *reason) {
    model.enabled[tag] = on;
    zones[tag].enable(on, reason); // repeinte si elle change ; inactive, elle passe le focus
}

void ScreenSpoolCalib::show_values() {
    const calib::Record rec = calib::record(slot);
    format_temperature(model.temperature.data(), model.temperature.size(), rec);
    model.has_temperature = rec.has_min_temperature();
    char name[24];
    atelier::spool_name(name, FilamentType::for_tool(VirtualToolIndex::from_raw(slot)));
    strlcpy(model.line.data(), name, model.line.size());
    StringViewUtf8Parameters<4> params;
    _("Slot %i").formatted(params, slot + 1).copyToRAM(model.slot);

    const calib::LastRun &run = calib::last_run();
    const bool has = !calib::is_running() && run.slot == slot && run.points >= 2;
    model.curve_title = has ? ui::tr(N_("Force")) : ui::Text {};
    if (has) {
        const float x_first = run.point[0].x, x_last = run.point[run.points - 1].x;
        StringViewUtf8Parameters<8> range;
        _("%d to %d°").formatted(range, int(std::lround(x_first)), int(std::lround(x_last))).copyToRAM(model.range);
    }
    graph.set_visible(has);
    graph.Invalidate();
    mark(spool_calib_page::card);
    mark(spool_calib_page::well);
}

void ScreenSpoolCalib::show_toggles() {
    model.csv_on = usb_curves();
    mark(style::with_ring(spool_calib_page::toggles));
}

void ScreenSpoolCalib::show_note() {
    StringViewUtf8Parameters<24> params;
    string_view_utf8 text;
    style::Tone tone = style::Tone::neutral;
    bool busy = false;
    int8_t percent = -1; // CAL-8 : comme l'écran du PA, un ton et l'avancement
    const bool mine = shown.slot == slot;
    // « 180° ou moins » : below_min_temperature() n'avertit jamais, la note ne le promet pas
    const bool at_floor = calib::record(slot).flags & calib::Record::temperature_floor;
    constexpr const char *floor_text = N_("Measured: this spool prints well even at the lowest temperature.");
    if (shown_pending) {
        text = _("Starting...");
        busy = true;
    } else if (shown_running && mine) {
        busy = true;
        switch (shown.phase) {
        case calib::Phase::bed:
            text = _("Heating the bed...");
            break;
        case calib::Phase::leveling:
            text = _("Probing the bed...");
            break;
        case calib::Phase::heating:
            text = _("Heating the nozzle to %d°").formatted(params, int(shown.temperature));
            break;
        case calib::Phase::priming:
            text = _("Purging...");
            break;
        case calib::Phase::measuring:
            text = _("Line at %d° (%d/%d)").formatted(params, int(shown.value), int(shown.step), int(shown.steps));
            percent = shown.steps ? int8_t(std::min(100, int(shown.step) * 100 / int(shown.steps))) : int8_t(-1);
            break;
        case calib::Phase::settling:
            text = _("Nozzle down to %d° (%d/%d)").formatted(params, int(shown.value), int(shown.step), int(shown.steps));
            break;
        default:
            text = _("Homing and moving...");
            break;
        }
    } else if (shown_other) { // CALIB-24 : aussi celle d'un autre emplacement ; n° 111 : de tout autre écran
        text = _("Another measurement is running.");
    } else if (marlin_client::is_printing()) {
        text = _("Not while printing.");
        tone = style::Tone::warning;
    } else if (mine && shown.phase == calib::Phase::done) {
        text = at_floor ? _(floor_text) : _("Measured and saved. You will be warned if a file prints this spool colder.");
        tone = style::Tone::ok;
    } else if (mine && shown.phase == calib::Phase::failed && shown.error != calib::Error::not_loaded) {
        text = spool_calib_error_text(shown.error);
        tone = shown.error == calib::Error::stopped ? style::Tone::neutral
            : shown.error == calib::Error::printing || shown.error == calib::Error::flexible ? style::Tone::warning
                                                                                            : style::Tone::danger;
    } else if (pa::flexible(slot)) {
        text = _("Flexible filament: not measured.");
        tone = style::Tone::warning;
    } else if (!loaded(slot)) {
        text = _("Load this spool into the nozzle to measure it.");
        tone = style::Tone::warning;
    } else if (calib::record(slot).has_min_temperature()) {
        text = at_floor ? _(floor_text) : _("You will be warned if a file prints this spool colder.");
    } else {
        text = _("Finds the lowest temperature that still prints this spool well (8 to 12 min).");
    }
    ::od3d::show_note(*this, model.foot, model.note, text, tone, busy, percent);
}

void ScreenSpoolCalib::update() {
    const bool running = calib::is_running();
    const uint16_t runs = calib::run_count();
    if (pending && (running || runs != runs_at_request)) {
        pending = false;
    }
    const calib::Status s = calib::status();
    const bool finished = runs != shown_runs || (shown_running && !running);
    const bool other = measure_running();
    if (running != shown_running || pending != shown_pending || !(s == shown) || finished || other != shown_other) {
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

    const bool ours = (running && s.slot == slot) || pending; // CALIB-24 : « Annuler » n'arrête que la mesure de cet emplacement
    const bool busy = running || pending || other;
    const bool printing = marlin_client::is_printing();
    // ECR-2 : pas pendant l'assistant, l'accéléromètre peut être sur la buse
    const bool flexible = pa::flexible(slot); // audit du 22/12, n° 106 : refusé avant la question, pas après
    const bool can_measure = !busy && !printing && !flexible && !calibration_assistant_active() && loaded(slot) && FilamentType::for_tool(VirtualToolIndex::from_raw(slot));
    window_t *const was = get_focused_child_window();
    // DESIGN-32 : comme les autres mesures, l'action en colonne 0 devient « Annuler » pendant la mesure (STYLE.md § 7)
    enable(Tag::tag_temp, ours || can_measure, why_off(busy, flexible ? ui::why::flexible : ui::why::load_first));
    if (ours != second_cancels) {
        second_cancels = ours; // libellé changé seulement quand il le faut : pas de redessin à chaque passage
        model.cancels = ours;
        mark(style::with_ring(spool_calib_page::button(Tag::tag_temp)));
    }
    spin_note(*this, model.chrome, model.foot);
    const calib::Record rec = calib::record(slot);
    enable(Tag::tag_second, !busy && rec.has_min_temperature(), busy ? ui::why::measuring : ui::why::not_measured);
    enable(Tag::tag_csv, !busy, ui::why::measuring);

    // Un élément éteint passe son focus à une voisine (Zone::enable) ; NAV-1 : s'il est parti sur l'en-tête ou un onglet (le
    // prochain clic ferait quitter l'écran), il revient à l'action de la colonne 0 (« Mesurer », « Annuler » pendant la mesure)
    if (window_t *focused = get_focused_child_window(); !focused || (focused != was && !has_zone(focused))) {
        if (window_t *next = zones[Tag::tag_temp].IsEnabled() ? &zones[Tag::tag_temp] : focused ? nullptr : GetFirstEnabledSubWin()) {
            next->SetFocus();
        }
    }
}

void ScreenSpoolCalib::measure() {
    if (!may_start_measure()) { // CALIB-9 : aussi pas derrière un autre G-code long (il partirait seul, plus tard)
        return;
    }
    if (!loaded(slot)) {
        MsgBoxWarning(_("Load this spool into the nozzle to measure it."), Responses_Ok);
        return;
    }
    const string_view_utf8 question = _("Start the measurement?\nThe sheet must be clean and the front of the bed free. The bed heats up, its front is measured, then lines are printed while the nozzle cools down step by step (8 to 12 min).");
    if (!confirm(question, style::Tone::neutral, ui::tr(N_("Start")), ui::tr(N_("Not now")))) {
        return;
    }
    if (measure_running()) {
        return; // une autre mesure a démarré pendant la question
    }
    char gcode[24];
    snprintf(gcode, sizeof(gcode), "M1996 P%u O%u", unsigned(slot), usb_curves() ? 1u : 0u);
    const uint16_t before = calib::run_count();
    if (marlin_client::gcode_try(gcode) == marlin_client::GcodeTryResult::Submitted) {
        runs_at_request = before;
        pending = true;
    }
}

void ScreenSpoolCalib::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::CHILD_CLICK: {
        switch (static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param))) {
        case Tag::tag_csv:
            set_usb_curves(!usb_curves());
            show_toggles();
            break;
        case Tag::tag_temp:
            // Comme l'écran du PA : le clic suit le libellé affiché (DESIGN-32 : « Annuler » à la place de l'action)
            if (second_cancels) {
                if ((calib::is_running() || pending) && confirm_stop_measure()) { // série de l'assistant : il passe à la suivante
                    calib::request_stop();
                }
            } else {
                measure();
            }
            break;
        case Tag::tag_second:
            // L'effacement se confirme
            if (confirm(_("Forget the min. temperature?\nThe one measured for this spool will be lost."), style::Tone::danger, ui::tr(N_("Forget")), ui::tr(N_("Keep")))) {
                calib::clear(slot);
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

} // namespace od3d
