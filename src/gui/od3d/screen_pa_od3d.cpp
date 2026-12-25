/// @file
#include "screen_pa_od3d.hpp"
#include "confirm_od3d.hpp"
#include "screen_calib_assistant_od3d.hpp" // confirm_stop_measure
#include "screen_spool_calib_od3d.hpp"
#include "accelerometer_guide_od3d.hpp" // measure_running
#include "menu_od3d.hpp" // section_tab

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <display.hpp>
#include <filament.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <window_msgbox.hpp>

namespace od3d {

namespace {

    // DESIGN-2 : couleurs fixes et distinctes, jamais l'accent (rouge comme le K haut dans 5 thèmes)
    constexpr Color color_low = style::curve_blue; ///< K le plus bas : le bleu des autres courbes (amortissement, dilatation)
    constexpr Color color_best = style::curve_green;
    constexpr Color color_high = style::danger;
    constexpr Color color_command = style::curve_grey;

    /// Courbes exportées sur la clé : choix gardé jusqu'au redémarrage (réglé sur l'écran Débit/T°)
    bool csv_on = true;

    /// La dernière mesure de l'emplacement a imprimé au moins une ligne : le choix à l'œil est possible
    bool has_lines(uint8_t slot) {
        const pa::LastRun &run = pa::last_run();
        return !pa::is_running() && run.slot == slot && run.points > 0;
    }

    /// La mesure n'a pas tranché, et l'une de ses lignes vient d'être choisie à l'œil : « choisissez la ligne » est fait
    bool picked(uint8_t slot) {
        const pa::LastRun &run = pa::last_run();
        const pa::Record rec = pa::record(slot);
        if (pa::status().error == pa::Error::stopped || !has_lines(slot) || !rec.has_k() || rec.source != pa::Record::chosen) {
            return false;
        }
        return std::any_of(run.k.begin(), run.k.begin() + run.points, [&](float k) { return pa::k_to_e4(k) == rec.k_e4; });
    }

    /// « 0.0350 » ; « -- » sans valeur
    void format_k(char *buf, size_t size, uint16_t k_e4) {
        if (k_e4 == pa::k_none) {
            strlcpy(buf, "--", size);
        } else {
            snprintf(buf, size, "%.4f", double(pa::k_from_e4(k_e4)));
        }
    }

    bool loaded(uint8_t slot) {
        return Slot::read(slot).loaded;
    }

    /// La mesure peut amener la bobine dans la buse (MMU actif), ou elle y est déjà
    bool reachable(uint8_t slot) {
        return loaded(slot) || atelier::mmu_active();
    }

    /// Emplacement dont l'écran doit proposer la mesure dès son ouverture (0xff : aucun)
    uint8_t autostart_slot = 0xff;

} // namespace

void open_pa(uint8_t slot, bool start) {
    autostart_slot = start ? slot : 0xff;
    Screens::Access()->Open(ScreenFactory::ScreenWithArg<ScreenPa>(slot));
}

void pa_progress(StringBuilder &sb, const pa::Status &s) {
    StringViewUtf8Parameters<24> params;
    char k[12];
    switch (s.phase) {
    case pa::Phase::bed:
        sb.append_string_view(_("Heating the bed..."));
        break;
    case pa::Phase::leveling:
        sb.append_string_view(_("Probing the bed..."));
        break;
    case pa::Phase::heating:
        sb.append_string_view(_("Heating the nozzle to %d°").formatted(params, int(s.temperature)));
        break;
    case pa::Phase::loading:
        sb.append_string_view(_("Loading filament"));
        break;
    case pa::Phase::priming:
        sb.append_string_view(_("Purging..."));
        break;
    case pa::Phase::measuring:
        format_k(k, sizeof(k), s.k_e4);
        sb.append_string_view(_("Line %d/%d: K = %s").formatted(params, int(s.step), int(s.steps), k));
        break;
    default:
        sb.append_string_view(_("Homing and moving..."));
        break;
    }
}

string_view_utf8 pa_error_text(const pa::Status &st, StringViewUtf8ParamBase &params, style::Tone &tone) {
    char k[12];
    string_view_utf8 text;
    format_k(k, sizeof(k), st.k_e4);
    tone = style::Tone::danger;
    switch (st.error) {
    case pa::Error::printing:
        text = _("Not while printing.");
        tone = style::Tone::warning;
        break;
    case pa::Error::homing:
        text = _("Homing failed.\nFree the head and the bed, then start again.");
        break;
    case pa::Error::no_room:
        text = _("No room for the test.\nNothing was changed.");
        break;
    case pa::Error::heating:
        text = _("The nozzle or the bed did not heat up.\nNothing was changed. Start again.");
        break;
    case pa::Error::leveling:
        text = _("Bed probing failed.\nClean the nozzle and the bed, start again.");
        break;
    case pa::Error::stopped:
        text = _("Measurement cancelled.");
        tone = style::Tone::neutral;
        break;
    case pa::Error::weak_signal:
        text = _("Force too weak to decide.\nPick the best line by eye.");
        tone = style::Tone::warning;
        break;
    case pa::Error::no_crossing:
    case pa::Error::too_few_points:
        text = _("No clear best line.\nPick it by eye.");
        tone = style::Tone::warning;
        break;
    case pa::Error::out_of_range:
        text = _("Unusual result (K = %s).\nPick the best line by eye.").formatted(params, k);
        tone = style::Tone::warning;
        break;
    case pa::Error::low_confidence:
        text = _("Unsure result (K = %s).\nPick the best line by eye.").formatted(params, k);
        tone = style::Tone::warning;
        break;
    case pa::Error::mmu:
        text = _("MMU not ready.\nWait a moment, then start again.");
        break;
    case pa::Error::load_failed:
        text = _("Spool not loaded: nothing measured.");
        break;
    case pa::Error::no_force:
        text = _("The nozzle did not touch the bed.\nClean the nozzle and the bed, start again.");
        break;
    case pa::Error::flexible:
        text = _("Flexible filament: not measured.");
        tone = style::Tone::warning;
        break;
    case pa::Error::no_memory:
        text = _("Not enough memory, try again later.");
        break;
    case pa::Error::not_loaded: // l'écran dit lui-même de charger la bobine ; le bilan de l'assistant, cette phrase
        text = _("Spool not loaded: nothing measured.");
        break;
    default:
        text = _("Invalid request.");
        break;
    }
    return text;
}

bool usb_curves() {
    return csv_on;
}

void set_usb_curves(bool set) {
    csv_on = set;
}

// ---- Courbe de force ----

PaGraph::PaGraph(window_t *parent, Rect16 rect, uint8_t slot)
    : window_t(parent, rect)
    , slot(slot) {}

// style-debut: courbe de force en fenêtre directe (le puits et la légende des trois K sont dans la page)
void PaGraph::unconditionalDraw() {
    const Rect16 r = GetRect();
    display::fill_rect(r, style::thumb_back);
    const pa::LastRun &run = pa::last_run();
    struct Curve {
        const pa::Waveform *wave;
        Color color;
    };
    const Curve curves[] = {
        { &run.low, color_low },
        { &run.high, color_high },
        { &run.best, color_best }, // dernière : dessinée par-dessus
    };

    // Échelle commune : 0 (palier lent) et 64 (palier rapide) toujours visibles
    const int16_t left = r.Left(), top = r.Top();
    const int16_t w = r.Width(), h = r.Height();
    int lo = 0, hi = 64;
    for (const Curve &c : curves) {
        if (c.wave->step_s > 0) {
            for (const int8_t v : c.wave->force) {
                lo = std::min<int>(lo, v);
                hi = std::max<int>(hi, v);
            }
        }
    }
    const auto y_of = [&](int v) { return uint16_t(top + h - 1 - (v - lo) * (h - 1) / std::max(1, hi - lo)); };
    const auto x_of = [&](size_t j) { return uint16_t(left + int(j) * (w - 1) / int(pa::Waveform::points - 1)); };
    display::fill_rect(Rect16(left, y_of(0), w, 1), style::line);
    display::fill_rect(Rect16(left, y_of(64), w, 1), style::line);

    const auto polyline = [&](const std::array<int8_t, pa::Waveform::points> &v, Color color, bool bold) {
        for (size_t j = 1; j < v.size(); ++j) {
            const point_ui16_t a { x_of(j - 1), y_of(v[j - 1]) }, b { x_of(j), y_of(v[j]) };
            display::draw_line(a, b, color);
            if (bold) {
                display::draw_line({ a.x, uint16_t(a.y + 1) }, { b.x, uint16_t(b.y + 1) }, color);
            }
        }
    };
    polyline(run.best.command, color_command, false);
    for (const Curve &c : curves) {
        if (c.wave->step_s > 0) {
            polyline(c.wave->force, c.color, c.wave == &run.best);
        }
    }
}
// style-fin

// ---- Écran ----

ScreenPa::ScreenPa(uint8_t slot)
    : ui::PageScreen(true, ui::paint<PaModel, draw_pa>, &model, &model.chrome, style::page_area)
    , slot(slot)
    , header(this, _("Slot %d · PA value").formatted(title_params, slot + 1), true)
    , wins(this, pa_toggle(0), PaModel::tag_wins)
    , pattern(this, pa_toggle(1), PaModel::tag_pattern)
    , lines(this, pa_toggle(2), PaModel::tag_lines)
    , action(this, foot_button(0), tag_foot)
    , calib(this, foot_button(1), tag_foot + 1)
    , clear(this, foot_button(2), tag_foot + 2)
    , graph(this, pa_curve(), slot)
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant la mesure
    model.foot.lines = pa_lines;
    model.value = { .label = ui::raw(spool_text.data()), .value = ui::raw(k_text.data()), .sub = ui::raw(sub_text.data()), .big = true }; // « Avance PA » : dans l'en-tête
    model.alert = ui::raw(alert_text.data());
    for (uint8_t i = 0; i < model.k.size(); ++i) {
        model.k[i] = ui::raw(legend_text[i].data());
    }
    model.foot.buttons[2] = { .label = ui::tr(N_("Forget this PA")), .look = ui::Look::outline }; // la question qui suit est en rouge
    model.foot.buttons[1] = { .label = ui::tr(N_("Min. temperature")) }; // toujours actif : on y regarde les valeurs même pendant une mesure ou une impression
    shown = pa::status();
    shown_running = pa::is_running();
    shown_runs = pa::run_count();
    show_values();
    show_toggles();
    show_note();
    update();
    if (action.IsEnabled()) {
        action.SetFocus();
    } else if (window_t *first = GetFirstEnabledSubWin()) {
        first->SetFocus();
    }
}

void ScreenPa::show_values() {
    const pa::Record rec = pa::record(slot);
    const bool to_measure = pa::needs_measure(slot); // jamais avec un K
    if (rec.has_k()) {
        format_k(k_text.data(), k_text.size(), rec.k_e4);
    } else {
        (to_measure ? _("To measure") : _("Not measured")).copyToRAM(k_text.data(), k_text.size());
    }
    model.value.tone = to_measure ? style::Tone::warning : style::Tone::neutral;
    model.lit = rec.has_k() || to_measure;
    StringViewUtf8Parameters<4> params;
    (rec.has_k() && rec.source == pa::Record::chosen ? _("Chosen by eye")
            : rec.has_k()                            ? (rec.applies() ? _("Reliable: %d%%") : _("Unsure: %d%%")).formatted(params, int(rec.confidence)) // CALIB-22 : 17 caractères
            : pa::stale(slot)                        ? _("Other nozzle/type") // audit du 22/12, n° 113 : mesuré, pour une autre
                                                     : string_view_utf8::MakeNULLSTR())
        .copyToRAM(sub_text.data(), sub_text.size());
    atelier::spool_name(spool_text, FilamentType::for_tool(VirtualToolIndex::from_raw(slot)));
    alert_text[0] = '\0';
    if (rec.has_k() && !rec.applies()) {
        _("Slicer PA used").copyToRAM(alert_text.data(), alert_text.size()); // M-10 : un K trop peu sûr compte comme mesuré, mais celui du trancheur sert
    }

    // La courbe de force et les trois K, dans l'ordre de lecture : bas, meilleur, haut
    const pa::LastRun &run = pa::last_run();
    model.curve = !pa::is_running() && run.slot == slot && run.best.step_s > 0;
    const pa::Waveform *waves[] = { &run.low, &run.best, &run.high };
    const float ks[] = { run.k_low, run.k_best, run.k_high };
    model.waves = 0;
    for (uint8_t i = 0; i < model.k.size(); ++i) {
        // DESIGN-36 : comme le K en grand ; « K » et son mot devant celui du milieu, le retenu, seul sur sa ligne (n° 110)
        snprintf(legend_text[i].data(), legend_text[i].size(), "%s%.4f", i == 1 ? "K " : "", double(ks[i]));
        model.waves |= waves[i]->step_s > 0 ? uint8_t(1u << i) : 0;
    }
    const size_t n = strlen(legend_text[1].data());
    legend_text[1][n] = ' ';
    _("best value").copyToRAM(legend_text[1].data() + n + 1, legend_text[1].size() - n - 1);
    graph.set_visible(model.curve);
    graph.Invalidate();
    mark(pa_panel());
    mark(pa_well());
}

void ScreenPa::show_toggles() {
    const bool on = pa::printer_wins();
    model.toggles[0] = { .label = ui::tr(N_("Printer PA")), .accessory = on ? ui::Accessory::toggle_on : ui::Accessory::toggle_off }; // l'interrupteur, comme dans les listes
    model.toggles[1] = { .label = pa::large_pattern() ? ui::tr(N_("Long test")) : ui::tr(N_("Short test")) };
    // Des lignes imprimées, mais pas de K sûr : la suite est ici, « à faire »
    model.toggles[2] = { .label = ui::tr(N_("Pick a line")), .look = has_lines(slot) && !pa::record(slot).applies() ? ui::Look::warning : ui::Look::raised };
    mark(pa_toggles());
}

void ScreenPa::show_note() {
    StringViewUtf8Parameters<80> params;
    char k[12];
    const bool mine = shown.slot == slot;
    if (shown_pending) {
        ::od3d::show_note(*this, model.foot, note_text, _("Starting..."), style::Tone::neutral, true);
        return;
    }
    if (shown_running && mine) {
        std::array<char, 64> progress;
        StringBuilder sb(progress);
        pa_progress(sb, shown);
        const int8_t percent = shown.phase == pa::Phase::measuring && shown.steps ? int8_t(std::min(100, int(shown.step) * 100 / int(shown.steps))) : int8_t(-1);
        ::od3d::show_note(*this, model.foot, note_text, string_view_utf8::MakeRAM(progress.data()), style::Tone::neutral, true, percent);
        return;
    }
    string_view_utf8 text;
    style::Tone tone = style::Tone::neutral;
    if (shown_other) {
        text = _("Another measurement is running."); // CALIB-24 : celle d'un autre emplacement, comme l'accélération du filament
    } else if (marlin_client::is_printing()) {
        text = _("Not while printing.");
        tone = style::Tone::warning;
    } else if (mine && (shown.phase == pa::Phase::done || picked(slot)) && pa::record(slot).has_k()) { // oublié depuis : la note de repos
        format_k(k, sizeof(k), pa::record(slot).k_e4);
        // Mesuré n'est pas utilisé (M-10) : l'un des trois, puis le K
        const bool sure = pa::record(slot).applies();
        std::array<char, 64> verdict;
        (!sure ? _("Unsure: not used. Pick a line.") : !pa::printer_wins() ? _("Good, but not used: Printer PA is off.")
                                                                           : _("Good: used for the next prints."))
            .copyToRAM(verdict.data(), verdict.size());
        tone = sure && pa::printer_wins() ? style::Tone::ok : style::Tone::warning;
        text = (shown.csv ? _("%s\nK = %s. Curves on the USB drive.") : string_view_utf8::MakeCPUFLASH("%s\nK = %s")).formatted(params, verdict.data(), k);
    } else if (mine && shown.phase == pa::Phase::failed && shown.error != pa::Error::not_loaded) {
        text = pa_error_text(shown, params, tone);
    } else if (pa::flexible(slot)) {
        text = _("Flexible filament: not measured.");
        tone = style::Tone::warning;
    } else if (!reachable(slot)) {
        text = _("This spool is not in the nozzle.\nLoad it to measure it.");
        tone = style::Tone::warning;
    } else if (pa::stale(slot)) {
        text = _("Nozzle or filament changed: measure again."); // la carte n'a la place que de le demander
        tone = style::Tone::warning;
    } else if (!loaded(slot)) {
        text = _("Loads the spool, then prints test lines in front.");
    } else {
        text = _("Prints one test line per K at the bed front.");
    }
    ::od3d::show_note(*this, model.foot, note_text, text, tone);
}

void ScreenPa::update() {
    const bool running = pa::is_running();
    const bool other = measure_running();
    const uint16_t runs = pa::run_count();
    if (pending && (running || runs != runs_at_request)) {
        pending = false;
    }
    const pa::Status s = pa::status();
    const bool finished = runs != shown_runs || (shown_running && !running);
    if (running != shown_running || other != shown_other || pending != shown_pending || !(s == shown) || finished) {
        shown_running = running;
        shown_other = other;
        shown_pending = pending;
        shown = s;
        shown_runs = runs;
        show_note();
        if (finished) {
            show_values();
            show_toggles();
        }
    }

    const bool busy = running || pending;
    const bool ours = (running && s.slot == slot) || pending; // CALIB-24 : « Annuler » n'arrête que la mesure de cet emplacement
    const bool printing = marlin_client::is_printing();
    // Pas pendant une autre mesure (audit du 22/12, n° 111) : elle passerait après ; ni pendant l'assistant
    // (ECR-2 : la buse chaufferait avec l'accéléromètre fixé dessus)
    const bool flexible = pa::flexible(slot); // audit du 22/12, n° 106 : refusé avant la question, pas après
    const bool can_measure = !busy && !other && !printing && !flexible && !calibration_assistant_active() && reachable(slot) && FilamentType::for_tool(VirtualToolIndex::from_raw(slot));
    show_action(*this, model.foot, action, ours, ours || can_measure, N_("Start"), &img::print_16x16, why_off(busy || other, flexible ? ui::why::flexible : ui::why::load_first));
    enable_button(*this, model.foot, clear, 2, !busy && pa::record(slot).has_k(), busy ? ui::why::measuring : ui::why::not_measured);
    // Bascules : le motif de la mesure en cours ne change pas ; la meilleure ligne, s'il y a des lignes
    const uint8_t toggles = uint8_t(1u | (busy ? 0u : 2u) | (has_lines(slot) ? 4u : 0u));
    // À chaque passage : la raison change sans que l'état change (Zone::enable ne redessine qu'au changement)
    pattern.enable(toggles & 2u, ui::why::measuring);
    // Audit du 22/12, n° 104 : un PA mesuré mais plus ses lignes (redémarrage, autre bobine) : pas « rien de mesuré »
    lines.enable(toggles & 4u, busy ? ui::why::measuring : pa::record(slot).has_k() ? ui::why::measure_again
                                                                                   : ui::why::not_measured);
    if (toggles != model.toggles_enabled) {
        model.toggles_enabled = toggles;
        mark(pa_toggles());
    }
    spin_note(*this, model.chrome, model.foot);

    // Un élément désactivé ne garde pas le focus (le retour de l'en-tête, premier élément, ferait quitter l'écran)
    if (window_t *focused = get_focused_child_window(); !focused || !focused->IsEnabled()) {
        if (window_t *next = action.IsEnabled() ? &action : GetFirstEnabledSubWin()) {
            next->SetFocus();
        }
    }
}

void ScreenPa::measure() {
    if (!may_start_measure()) {
        return;
    }
    if (!reachable(slot)) {
        MsgBoxWarning(_("Load this spool into the nozzle to measure it."), Responses_Ok);
        return;
    }
    const bool large = pa::large_pattern();
    const string_view_utf8 question = loaded(slot)
        ? (large ? _("Start the measurement?\nThe sheet must be clean and the front of the bed free. The bed heats up, its front is measured, then one test line per K is printed there (6 to 10 min).")
                 : _("Start the measurement?\nThe sheet must be clean and the front of the bed free. The bed heats up, its front is measured, then 4 to 8 test lines are printed there (4 to 6 min)."))
        : (large ? _("Start the measurement?\nThe sheet must be clean and the front of the bed free. The spool is loaded, the bed heats up, its front is measured, then one test line per K is printed there (8 to 12 min).")
                 : _("Start the measurement?\nThe sheet must be clean and the front of the bed free. The spool is loaded, the bed heats up, its front is measured, then 4 to 8 test lines are printed there (6 to 8 min)."));
    if (!confirm(question, style::Tone::neutral, ui::tr(N_("Start")), ui::tr(N_("Not now")))) {
        return;
    }
    char gcode[24];
    snprintf(gcode, sizeof(gcode), "M1994 P%u V%u O%u", unsigned(slot), large ? 0u : 1u, csv_on ? 1u : 0u);
    const uint16_t before = pa::run_count();
    if (marlin_client::gcode_try(gcode) == marlin_client::GcodeTryResult::Submitted) {
        runs_at_request = before;
        pending = true;
    }
}

void ScreenPa::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        // « Calibrer le PA » de la fiche de la bobine : la mesure est proposée une fois, l'écran déjà affiché
        if (autostart_slot == slot) {
            autostart_slot = 0xff;
            if (action.IsEnabled() && model.foot.buttons[0].look == ui::Look::primary) {
                measure();
            }
        }
        break;

    case GUI_event_t::CHILD_CLICK: {
        switch (static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param))) {
        case PaModel::tag_wins:
            pa::set_printer_wins(!pa::printer_wins());
            show_toggles();
            show_values(); // « PA à mesurer » suit le réglage
            show_note(); // « Bon, mais inutilisé » aussi
            break;
        case PaModel::tag_pattern:
            pa::set_large_pattern(!pa::large_pattern());
            show_toggles();
            break;
        case PaModel::tag_lines:
            if (has_lines(slot)) {
                Screens::Access()->Open(ScreenFactory::ScreenWithArg<ScreenPaLines>(slot));
                return;
            }
            break;
        case tag_foot:
            // Le clic fait ce que dit le libellé affiché : « Annuler » devenu « Démarrer » sous le doigt à la fin d'une mesure
            // ne relance rien
            if (model.foot.buttons[0].look == ui::Look::outline) {
                if ((pa::is_running() || pending) && confirm_stop_measure()) { // série de l'assistant : il passe à la suivante
                    pa::request_stop();
                }
            } else {
                measure();
            }
            break;
        case tag_foot + 2:
            // L'effacement se confirme (retour du 23/11 : un K mesuré perdu)
            if (confirm(_("Forget the measured PA of this spool?"), style::Tone::danger, ui::tr(N_("Forget")), ui::tr(N_("Keep")))) {
                pa::clear(slot);
                show_values();
                show_toggles();
                show_note();
            }
            break;
        case tag_foot + 1:
            open_spool_calib(slot);
            return;
        }
        update();
        return;
    }

    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param); // BUG-2 : la base reçoit tous les autres événements
}

// ---- Meilleure ligne ----

ScreenPaLines::ScreenPaLines(uint8_t slot)
    : ScreenPaLines(slot, std::make_index_sequence<PaLinesModel::max_lines>()) {}

template <size_t... I>
ScreenPaLines::ScreenPaLines(uint8_t slot, std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<PaLinesModel, draw_pa_lines>, &model, &model.chrome, style::page_area)
    , slot(slot)
    , header(this, _("Slot %d · Best line").formatted(title_params, slot + 1), true)
    , zones { ui::Zone(this, pa_line(I), uint8_t(tag_body + I))... }
    , tabs(this, section_tab()) {
    static_assert(pa::max_lines <= PaLinesModel::max_lines, "une cible par ligne");
    (pa::last_run().compact ? _("Line 1 is at the front; lines follow the test order, not K (see each button). Pick the line with the most even width.")
                            : _("Line 1 is at the front; count the ticks right of each line (long tick = 5). Pick the line with the most even width."))
        .copyToRAM(help_text.data(), help_text.size());
    model.help = ui::raw(help_text.data());

    const pa::LastRun &run = pa::last_run();
    const uint8_t count = run.slot == slot ? std::min<uint8_t>(run.points, pa::max_lines) : 0;
    const pa::Record rec = pa::record(slot);
    model.count = count;
    window_t *focus = nullptr;
    for (uint8_t i = 0; i < PaLinesModel::max_lines; ++i) {
        if (i >= count) {
            zones[i].Hide();
            zones[i].enable(false);
            continue;
        }
        snprintf(line_text[i].data(), line_text[i].size(), "%u\nK %.4f", unsigned(i + 1), double(run.k[i]));
        model.lines[i] = ui::raw(line_text[i].data());
        const bool saved = rec.has_k() && rec.k_e4 == pa::k_to_e4(run.k[i]);
        if (saved) {
            model.saved = i;
        }
        if (!focus || saved) {
            focus = &zones[i];
        }
    }
    if (focus) {
        focus->SetFocus();
    }
}

void ScreenPaLines::choose(uint8_t index) {
    const pa::LastRun &run = pa::last_run();
    if (run.slot != slot || index >= run.points) {
        return;
    }
    char k[12];
    format_k(k, sizeof(k), pa::k_to_e4(run.k[index]));
    StringViewUtf8Parameters<16> params;
    if (!confirm(_("Save line %d?\nK = %s for this spool.").formatted(params, int(index + 1), k), style::Tone::neutral, ui::tr(N_("Save")), ui::tr(N_("Cancel")))) {
        return;
    }
    if (pa::choose_line(slot, index)) {
        Screens::Access()->close_screen();
    }
}

void ScreenPaLines::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::CHILD_CLICK) {
        const uintptr_t tag = reinterpret_cast<uintptr_t>(param);
        if (tag >= tag_body && tag < tag_body + pa::max_lines) {
            choose(uint8_t(tag - tag_body));
        }
        return;
    }
    ui::PageScreen::windowEvent(sender, event, param); // BUG-2 : la base reçoit tous les autres événements
}

} // namespace od3d
