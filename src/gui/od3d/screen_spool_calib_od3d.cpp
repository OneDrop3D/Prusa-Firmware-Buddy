/// @file
#include "screen_spool_calib_od3d.hpp"
#include "screen_calib_assistant_od3d.hpp" // confirm_stop_measure
#include "screen_pa_od3d.hpp"
#include "menu_od3d.hpp"
#include "page_mmu_speed_od3d.hpp" // measure::note_columns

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
    constexpr Color color_reference = style::curve_grey;
    const Color &color_result = style::accent;
    constexpr Color color_threshold = style::danger;

    /// « 18.5 » ; « >=30.0 » pour une borne basse
    void format_flow(char *buf, size_t size, const calib::Record &r) {
        if (!r.has_flow()) {
            strlcpy(buf, "-", size);
        } else {
            snprintf(buf, size, "%s%.1f mm3/s", (r.flags & calib::Record::flow_lower_bound) ? ">=" : "", double(calib::flow_from_e1(r.max_flow_e1)));
        }
    }

    /// « 195° » ; « <=180° » quand le plancher est atteint (on pourrait descendre plus bas)
    void format_temperature(char *buf, size_t size, const calib::Record &r) {
        if (!r.has_min_temperature()) {
            strlcpy(buf, "-", size);
        } else {
            snprintf(buf, size, "%s%d\xC2\xB0", (r.flags & calib::Record::temperature_floor) ? "<=" : "", int(r.min_temperature));
        }
    }

    bool loaded(uint8_t slot) {
        return Slot::read(slot).loaded;
    }

    /// Une mesure par la cellule de charge occupe l'imprimante (la nôtre ou celle du PA)
    bool any_running() {
        return calib::is_running() || pa::is_running();
    }

} // namespace

void open_spool_calib(uint8_t slot) {
    Screens::Access()->Open(ScreenFactory::ScreenWithArg<ScreenSpoolCalib>(slot));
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
    const bool flow = run.kind == calib::Kind::flow;
    const float sign = flow ? run.knee.sign : run.min_temp.sign;
    const size_t n = run.points;
    if (calib::is_running() || run.slot != slot || n < 2) {
        return; // caché sans courbe (ScreenSpoolCalib::show_values) ; une mesure en cours réécrit ses points
    }
    const float x_first = run.point[0].x, x_last = run.point[n - 1].x;

    // Zone de tracé : X des paliers dans l'ordre de la mesure (débit croissant, température décroissante), force de 0
    // au plus fort (avec le seuil de F6)
    const int16_t left = r.Left(), top = r.Top();
    const int16_t w = r.Width(), h = r.Height();
    float hi = 1.f;
    for (size_t i = 0; i < n; ++i) {
        hi = std::max(hi, sign * run.point[i].force_g);
    }
    const float threshold = run.max_ratio * run.min_temp.reference_g;
    if (!flow && run.min_temp.reference_g > 0) {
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

    // Loi de référence de F5 (gris), seuil de F6 (rouge, trait plein)
    if (flow && run.knee.a > 0) {
        constexpr int samples = 32;
        point_ui16_t prev {};
        for (int j = 0; j <= samples; ++j) {
            const float q = x_first + span * float(j) / float(samples);
            const point_ui16_t p { x_of(q), y_of(run.knee.reference(q)) };
            if (j > 0) {
                display::draw_line(prev, p, color_reference);
            }
            prev = p;
        }
    }
    if (!flow && run.min_temp.reference_g > 0) {
        display::fill_rect(Rect16(left, y_of(threshold), w, 1), color_threshold);
    }

    // Résultat : trait vertical au coude (F5) ou à la température retenue (F6)
    float result = NAN;
    if (flow && (run.knee.fit == calib::KneeFit::found || run.knee.fit == calib::KneeFit::not_reached)) {
        result = run.knee.flow;
    } else if (!flow && (run.min_temp.fit == calib::MinTempFit::found || run.min_temp.fit == calib::MinTempFit::floor_reached)) {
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
    , header(this, _("Slot %d · Flow/temp").formatted(title_params, slot + 1), true)
    , zones { ui::Zone(this, spool_calib_page::button(I), I)... }
    , graph(this, spool_calib_page::curve, slot)
    , tabs(this, section_tab()) { // O1 : l'onglet d'où l'on vient (l'écran du PA, la pastille, l'assistant)
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant la mesure
    model.enabled.fill(true);
    shown = calib::status();
    shown_running = calib::is_running();
    shown_runs = calib::run_count();
    shown_pa_running = pa::is_running();
    show_values();
    show_toggles();
    show_note();
    update();
    if (model.enabled[Tag::tag_flow]) {
        zones[Tag::tag_flow].SetFocus();
    } else if (window_t *first = GetFirstEnabledSubWin()) {
        first->SetFocus();
    }
}

void ScreenSpoolCalib::enable(uint8_t tag, bool on) {
    model.enabled[tag] = on;
    zones[tag].enable(on); // repeinte si elle change ; inactive, elle passe le focus
}

void ScreenSpoolCalib::show_values() {
    const calib::Record rec = calib::record(slot);
    format_flow(model.flow.data(), model.flow.size(), rec);
    model.has_flow = rec.has_flow();
    format_temperature(model.temperature.data(), model.temperature.size(), rec);
    model.has_temperature = rec.has_min_temperature();
    // Limite en vigueur si le réglage est actif, sinon la matière
    model.limit = calib::flow_limit_enabled() && rec.has_flow();
    if (model.limit) {
        StringViewUtf8Parameters<12> params;
        char value[12];
        snprintf(value, sizeof(value), "%.1f", double(std::clamp(calib::flow_from_e1(rec.max_flow_e1), calib::flow_limit_floor, calib::flow_ceiling)));
        _("Limit: %s mm3/s").formatted(params, value).copyToRAM(model.line);
    } else {
        char name[24];
        atelier::spool_name(name, FilamentType::for_tool(VirtualToolIndex::from_raw(slot)));
        strlcpy(model.line.data(), name, model.line.size());
    }

    const calib::LastRun &run = calib::last_run();
    const bool has = !calib::is_running() && run.slot == slot && run.points >= 2;
    const bool flow = run.kind == calib::Kind::flow;
    model.curve_title = !has ? ui::Text {} : flow ? ui::tr(N_("Force/flow"))
                                                  : ui::tr(N_("Force/temp."));
    if (has) {
        const float x_first = run.point[0].x, x_last = run.point[run.points - 1].x;
        if (flow) {
            snprintf(model.range.data(), model.range.size(), "%.0f-%.0f mm3/s", double(x_first), double(x_last));
        } else {
            snprintf(model.range.data(), model.range.size(), "%.0f-%.0f\xC2\xB0", double(x_first), double(x_last));
        }
    }
    graph.set_visible(has);
    graph.Invalidate();
    mark(spool_calib_page::card);
    mark(spool_calib_page::well);
}

void ScreenSpoolCalib::show_toggles() {
    model.limit_on = calib::flow_limit_enabled();
    model.csv_on = usb_curves();
    mark(style::with_ring(spool_calib_page::toggles));
}

void ScreenSpoolCalib::show_note() {
    StringViewUtf8Parameters<24> params;
    char value[12];
    string_view_utf8 text;
    const bool mine = shown.slot == slot;
    const bool flow = shown.kind == calib::Kind::flow;
    if (shown_pending) {
        text = _("Starting...");
    } else if (shown_running && mine) {
        switch (shown.phase) {
        case calib::Phase::bed:
            text = _("Heating the bed...");
            break;
        case calib::Phase::leveling:
            text = _("Probing bed");
            break;
        case calib::Phase::heating:
            text = _("Heating the nozzle to %d°").formatted(params, int(shown.temperature));
            break;
        case calib::Phase::priming:
            text = _("Purging...");
            break;
        case calib::Phase::measuring:
            if (flow) {
                snprintf(value, sizeof(value), "%.1f", double(shown.value) / 10.0);
                text = _("Line at %s mm3/s (%d/%d)").formatted(params, value, int(shown.step), int(shown.steps));
            } else {
                text = _("Line at %d° (%d/%d)").formatted(params, int(shown.value), int(shown.step), int(shown.steps));
            }
            break;
        case calib::Phase::settling:
            text = _("Nozzle down to %d° (%d/%d)").formatted(params, int(shown.value), int(shown.step), int(shown.steps));
            break;
        default:
            text = _("Homing and moving...");
            break;
        }
    } else if (shown_pa_running) {
        text = _("Another measurement is running.");
    } else if (marlin_client::is_printing()) {
        text = _("Not while printing.");
    } else if (mine && shown.phase == calib::Phase::done) {
        if (flow) {
            snprintf(value, sizeof(value), "%.1f", double(shown.value) / 10.0);
            text = _("Max flow measured: %s mm3/s").formatted(params, value);
        } else {
            text = _("Min. temperature measured: %d°").formatted(params, int(shown.value));
        }
    } else if (mine && shown.phase == calib::Phase::failed && shown.error != calib::Error::not_loaded) {
        switch (shown.error) {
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
        default:
            text = _("Invalid request.");
            break;
        }
    } else if (!loaded(slot)) {
        text = _("Load this spool into the nozzle to measure it.");
    } else {
        text = _("Prints test lines at the bed front.");
    }
    text.copyToRAM(model.note);
    text::wrap(model.note.data(), measure::note_columns);
    mark(layout::note(SpoolCalibModel::note_lines));
}

void ScreenSpoolCalib::update() {
    const bool running = calib::is_running();
    const uint16_t runs = calib::run_count();
    if (pending && (running || runs != runs_at_request)) {
        pending = false;
    }
    const calib::Status s = calib::status();
    const bool finished = runs != shown_runs || (shown_running && !running);
    const bool pa_running = pa::is_running();
    if (running != shown_running || pending != shown_pending || !(s == shown) || finished || pa_running != shown_pa_running) {
        shown_pa_running = pa_running;
        shown_running = running;
        shown_pending = pending;
        shown = s;
        shown_runs = runs;
        show_note();
        if (finished) {
            show_values();
        }
    }

    const bool ours = running || pending;
    const bool busy = ours || pa_running;
    const bool printing = marlin_client::is_printing();
    // ECR-2 : pas pendant l'assistant, l'accéléromètre peut être sur la buse
    const bool can_measure = !busy && !printing && !calibration_assistant_active() && loaded(slot) && FilamentType::for_tool(VirtualToolIndex::from_raw(slot));
    enable(Tag::tag_flow, can_measure);
    enable(Tag::tag_temp, can_measure);
    if (ours != second_cancels) {
        second_cancels = ours; // libellé changé seulement quand il le faut : pas de redessin à chaque passage
        model.cancels = ours;
        mark(style::with_ring(spool_calib_page::button(Tag::tag_second)));
    }
    const calib::Record rec = calib::record(slot);
    enable(Tag::tag_second, ours || (!busy && (rec.has_flow() || rec.has_min_temperature())));
    enable(Tag::tag_limit, true);
    enable(Tag::tag_csv, !busy);

    // Un élément désactivé ne garde pas le focus ; pendant la mesure il va à « Annuler » (le retour de l'en-tête,
    // premier élément, ferait quitter l'écran au prochain clic)
    if (window_t *focused = get_focused_child_window(); !focused || !focused->IsEnabled()) {
        if (window_t *next = ours && zones[Tag::tag_second].IsEnabled() ? &zones[Tag::tag_second] : GetFirstEnabledSubWin()) {
            next->SetFocus();
        }
    }
}

void ScreenSpoolCalib::measure(calib::Kind kind) {
    if (marlin_client::is_printing()) {
        MsgBoxWarning(_("Not while printing."), Responses_Ok);
        return;
    }
    if (!loaded(slot)) {
        MsgBoxWarning(_("Load this spool into the nozzle to measure it."), Responses_Ok);
        return;
    }
    const bool flow = kind == calib::Kind::flow;
    const string_view_utf8 question = flow
        ? _("Clean sheet in place, front of the bed free? The bed heats up, its front is probed, then lines are printed there faster and faster (5 to 8 min). Start?")
        : _("Clean sheet in place, front of the bed free? The bed heats up, its front is probed, then lines are printed there while the nozzle cools down step by step (8 to 12 min). Start?");
    if (MsgBoxQuestion(question, Responses_YesNo) != Response::Yes) {
        return;
    }
    if (any_running()) {
        return; // une autre mesure a démarré pendant la question
    }
    char gcode[24];
    snprintf(gcode, sizeof(gcode), "%s P%u O%u", flow ? "M1995" : "M1996", unsigned(slot), usb_curves() ? 1u : 0u);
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
        case Tag::tag_limit:
            calib::set_flow_limit_enabled(!calib::flow_limit_enabled());
            show_toggles();
            show_values(); // « Limite : … » suit le réglage
            break;
        case Tag::tag_csv:
            set_usb_curves(!usb_curves());
            show_toggles();
            break;
        case Tag::tag_flow:
            measure(calib::Kind::flow);
            break;
        case Tag::tag_temp:
            measure(calib::Kind::temperature);
            break;
        case Tag::tag_second:
            // Comme l'écran du PA : le clic suit le libellé affiché, l'effacement se confirme
            if (second_cancels) {
                if ((calib::is_running() || pending) && confirm_stop_measure()) { // série de l'assistant : il passe à la suivante
                    calib::request_stop();
                }
            } else if (MsgBoxQuestion(_("Forget the measured values of this spool?"), Responses_YesNo, 1) == Response::Yes) {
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
