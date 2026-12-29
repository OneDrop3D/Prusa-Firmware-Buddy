/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.11, fiche T107) : les calibrations et l'assistant dans le banc
/// d'images, avec les vraies fonctions de dessin (page_calibrations_od3d) : chaque écran au repos, en mesure, fini et en
/// échec. Sur l'imprimante, l'en-tête et les onglets sont des fenêtres, et les courbes des fenêtres directes posées dans
/// leur puits (chart_area) : ici ui::header, ui::tab_bar et une courbe d'exemple en tiennent lieu.
#include "banc.hpp"

#include <gui/od3d/page_calibrations_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace od3d;

namespace {

using style::Tone;

template <size_t N>
void set(std::array<char, N> &out, const char *s) {
    size_t i = 0;
    for (; s[i] && i + 1 < N; ++i) {
        out[i] = s[i];
    }
    out[i] = '\0';
}

/// title : un msgid (traduit, comme l'écran), ou un titre mis en forme en français
ui::Chrome chrome_of(const char *title, uint8_t tab = 3) {
    ui::Chrome ch { .title = ui::tr(title), .has_back = true, .nozzle = 24, .bed = 21, .chamber = 22, .network = &img::lan_16x16, .tab = tab };
    set(ch.clock, "19:43");
    return ch;
}

/// Les textes d'exemple vivent ici le temps du banc (ui::raw garde l'adresse)
const char *keep(std::string s, uint8_t lines = UINT8_MAX, int max = INT16_MAX) {
    static std::vector<std::unique_ptr<std::string>> kept;
    kept.push_back(std::make_unique<std::string>(std::move(s)));
    std::string &t = *kept.back();
    text::wrap(t.data(), max, lines);
    return t.c_str();
}

/// Le vrai texte de l'écran : msgid traduit, puis ses valeurs
template <class... Args>
const char *say(const char *msgid, Args... args) {
    char format[256], out[256];
    ui::translate(msgid).copyToRAM(format, sizeof(format));
    if constexpr (sizeof...(Args) == 0) {
        return keep(format);
    } else {
        snprintf(out, sizeof(out), format, args...);
        return keep(out);
    }
}

MeasureFoot foot(const char *text, uint8_t lines, Tone tone = Tone::neutral) {
    return MeasureFoot { .note = ui::raw(keep(text)), .tone = tone, .lines = lines };
}

MeasureFoot busy(const char *text, uint8_t lines, int8_t percent) {
    return MeasureFoot { .note = ui::raw(keep(text)), .busy = true, .percent = percent, .lines = lines };
}

/// Une courbe d'exemple dans un puits : un pic, comme la fenêtre directe de l'imprimante
struct Curve {
    Rect16 r;
    const Color *color; ///< le jeton, lu au dessin (le thème change)
    float peak, width, height; ///< position (0 à 1), largeur, hauteur du pic (0 à 1)
    bool fill = false;
};

Color curve_point(const void *ctx, int x, int y, Color under) {
    const Curve &k = *static_cast<const Curve *>(ctx);
    const float t = float(x - k.r.Left()) / float(k.r.Width());
    const float d = (t - k.peak) / k.width;
    const float v = 0.08f + k.height / (1.f + d * d);
    const int up = k.r.Top() + k.r.Height() - 1 - y;
    const int top = int(v * float(k.r.Height() - 1));
    return (k.fill ? up <= top : std::abs(up - top) <= 1) ? *k.color : under;
}

void curve(ui::Canvas &c, const Curve &k) {
    c.pixels(k.r, curve_point, &k);
}

template <class Model, void (*draw)(ui::Canvas &, const Model &)>
struct Page {
    Model m;
    std::vector<Curve> curves;
    static void paint(ui::Canvas &c, const Page &p) {
        draw(c, p.m);
        for (const Curve &k : p.curves) {
            curve(c, k);
        }
        ui::header(c, p.m.chrome);
        ui::tab_bar(c, p.m.chrome);
    }
};

template <class P>
void show(const char *name, const P &p) {
    banc::page(name, &P::paint, p);
}

/// Une page sans courbe d'exemple, avec l'en-tête et les onglets
template <class Model, void (*draw)(ui::Canvas &, const Model &)>
void show(const char *name, const Model &m) {
    show(name, Page<Model, draw> { .m = m });
}

// ---- Réponse du ventilateur ----

using FanPage = Page<FanModel, draw_fan>;

FanPage fan(const char *rise, const char *lead, const char *rpm, MeasureFoot f, float done) {
    FanPage p { .m = { .chrome = chrome_of(N_("Fans")), .rise = ui::raw(rise), .lead = ui::raw(lead), .rpm = ui::raw(rpm), .range = ui::raw("0-8 s"), .curve = done > 0, .foot = f } };
    if (done > 0) {
        Rect16 r = fan_curve();
        r = Rect16(r.Left(), r.Top(), uint16_t(r.Width() * done), r.Height());
        p.curves.push_back({ r, &style::curve_blue, 1.f, 0.4f, 0.8f, true });
    }
    return p;
}

/// Le bouton de gauche de tous les écrans de mesure
MeasureFoot with_start(MeasureFoot f) {
    f.buttons[0] = action_button(f.busy, N_("Start"), &img::print_16x16);
    return f;
}

/// Et le repli, en dernière colonne
MeasureFoot with_prusa(MeasureFoot f, bool active) {
    f = with_start(f);
    f.buttons[2] = { .label = ui::tr(N_("Prusa value")), .icon = &img::reset_16x16, .look = ui::Look::outline };
    f.enabled = active ? 0b101 : 0b001;
    return f;
}

void fans() {
    const char *not_measured = say(N_("Not measured"));
    show("calib-ventilateur", fan(not_measured, "0.4 s", "", with_start(foot(say(N_("Runs the print fan at full speed for about 8 s, without heating.\nThen sets the fan lead.")), fan_lines)), 0));
    show("calib-ventilateur-mesure", fan(not_measured, "0.4 s", "", with_start(busy(say(N_("Measuring the print fan: %d%%"), 45), fan_lines, 45)), 0.45f));
    show("calib-ventilateur-fini", fan("0.42 s", "0.7 s", keep(say(N_("%d RPM"), 6850)), with_start(foot(say(N_("Good: already applied.\nFan lead: from %s to %s."), "0.4 s", "0.7 s"), fan_lines, Tone::ok)), 1));
    show("calib-ventilateur-echec", fan(not_measured, "0.4 s", "", with_start(foot(say(N_("No fan speed read: fan lead unchanged.\nCheck that the fan turns, then start again.")), fan_lines, Tone::danger)), 0));
}

// ---- Amortissement ----

using DampingPage = Page<DampingModel, draw_damping>;

DampingPage damping(bool measured, MeasureFoot f, bool y = true) {
    DampingPage p { .m = { .chrome = chrome_of(N_("Axis damping")), .range = ui::raw("5-150 Hz"), .curve = measured, .foot = f } };
    const char *good = say(N_("passes")), *none = say(N_("Not measured"));
    p.m.axes = { {
        { .label = ui::raw(measured ? keep(std::string(say(N_("X axis"))) + " \xC2\xB7 48.0 Hz") : say(N_("X axis"))), .value = ui::raw(measured ? "0.082" : none), .sub = ui::raw(measured ? good : ""), .big = true },
        { .label = ui::raw(measured && y ? keep(std::string(say(N_("Y axis"))) + " \xC2\xB7 41.0 Hz") : say(N_("Y axis"))), .value = ui::raw(measured && y ? "0.095" : none), .sub = ui::raw(measured && y ? good : ""), .big = true },
    } };
    p.m.measured = { measured, measured && y };
    if (measured) {
        p.curves.push_back({ damping_curves(), &style::curve_blue, 0.28f, 0.07f, 0.7f });
        if (y) {
            p.curves.push_back({ damping_curves(), &style::curve_green, 0.35f, 0.08f, 0.8f });
        }
    }
    return p;
}

void dampings() {
    const auto buttons = [](MeasureFoot f, uint8_t enabled) {
        f = with_prusa(f, true);
        f.buttons[1] = { .label = ui::tr(N_("Apply")) };
        f.next = 1;
        f.enabled = enabled;
        return f;
    };
    show("calib-amortissement", damping(false, buttons(foot(say(N_("Attach the accelerometer to the nozzle.\nThen Start: X and Y, about 4 min.")), damping_lines), 0b001)));
    show("calib-amortissement-origine", damping(false, buttons(foot(say(N_("Keep the accelerometer off the nozzle for now. Start homes the printer first.")), damping_lines), 0b001)));
    show("calib-amortissement-mesure", damping(true, buttons(busy(say(N_("Measuring %c axis\n%d%%, about %d min left"), 'Y', 60, minutes_to_go(4, 60)), damping_lines, 60), 0b001), false));
    show("calib-amortissement-fini", damping(true, buttons(foot(say(N_("Good: press Apply to use it.\nIn use now: X %s, Y %s (Prusa %s)."), "0.100", "0.100", "0.100"), damping_lines, Tone::ok), 0b011)));
    show("calib-amortissement-applique", damping(true, buttons(foot(say(N_("Good: already applied.\nIn use now: X %s, Y %s (Prusa %s)."), "0.082", "0.095", "0.100"), damping_lines, Tone::ok), 0b101)));
    DampingPage bad = damping(true, buttons(foot(say(N_("Outside 0.05 to 0.15: nothing to apply.\nCheck the accelerometer, then start again.")), damping_lines, Tone::warning), 0b001));
    for (ui::ValueSpec &a : bad.m.axes) {
        a.value = ui::raw("0.210");
        a.sub = ui::raw(say(N_("outside the limits")));
        a.tone = Tone::warning;
    }
    show("calib-amortissement-refuse", bad);
    show("calib-amortissement-echec", damping(false, buttons(foot(say(N_("Accelerometer not responding.\nCheck its cable and its mount, then start again.")), damping_lines, Tone::danger), 0b101)));
}

/// Input shaper (18/12) : la même page, en mesure puis au bilan
void shapers() {
    DampingPage p = damping(true, with_start(busy(say(N_("Measuring %c axis: %d%%"), 'Y', 40), damping_lines, 40)));
    p.m.chrome = chrome_of(N_("Ringing"));
    p.m.range = ui::raw("30-99 Hz");
    p.m.axes = { {
        { .label = ui::tr(N_("X axis")), .value = ui::raw("MZV 62.2 Hz"), .sub = ui::raw(""), .big = true },
        { .label = ui::tr(N_("Y axis")), .value = ui::raw("MZV 46.8 Hz"), .sub = ui::raw(""), .big = true },
    } };
    p.m.foot.buttons[2] = { .label = ui::tr(N_("Hide")), .look = ui::Look::outline };
    show("calib-input-shaper-mesure", p);
    auto buttons = p.m.foot.buttons;
    buttons[0] = {}; // plus rien à annuler
    buttons[2].label = ui::tr(N_("Close"));
    p.m.foot = foot(say(N_("Good: already applied.\nVibrations vs before (estimated):\nX %+d%%, Y %+d%%"), -77, -84), damping_lines, Tone::ok);
    p.m.foot.buttons = buttons;
    p.m.axes[0].value = ui::raw("MZV 59.6 Hz");
    p.m.axes[0].sub = ui::raw(keep(std::string(say(N_("before"))) + " 62.2 Hz"));
    p.m.axes[1].value = ui::raw("MZV 47.0 Hz");
    p.m.axes[1].sub = ui::raw(keep(std::string(say(N_("before"))) + " EI 46.8")) /* un autre filtre avant */;
    show("calib-input-shaper-fini", p);
}

// ---- Dilatation de la buse ----

using ExpansionPage = Page<ExpansionModel, draw_expansion>;

/// La vraie courbe : une droite qui monte et ses paliers ; ici la droite seule
ExpansionPage expansion(const char *title, const char *slope, Tone tone, const char *spread, bool curve, MeasureFoot f) {
    ExpansionPage p { .m = { .chrome = chrome_of(N_("Nozzle expansion")), .curve = curve, .foot = f } };
    p.m.slope = { .label = ui::raw(title), .value = ui::raw(slope), .sub = ui::raw(curve ? "Prusa 0.120 \xC2\xB5m/\xC2\xB0" "C" : ""), .tone = tone, .big = true };
    p.m.at_250 = ui::raw(curve ? say(N_("250\xC2\xB0""C: %+.1f \xC2\xB5m"), 0.9) : ""); // celle de Prusa en service : la pente seule
    p.m.spread = ui::raw(spread);
    if (curve) {
        p.curves.push_back({ expansion_chart(), &style::text_strong, 0.5f, 2.f, 0.5f });
    }
    return p;
}

void expansions() {
    const char *measured = say(N_("Measured"));
    show("calib-dilatation", expansion(say(N_("Prusa value")), "0.120 \xC2\xB5m/\xC2\xB0" "C", Tone::neutral, "", false,
        with_prusa(foot(say(N_("Empty nozzle, clear bed. About 10 min.\nProbes the center from 170 to 260\xC2\xB0""C and back, and cleans the nozzle.")), expansion_lines), false)));
    show("calib-dilatation-debut", expansion(say(N_("Prusa value")), "0.120 \xC2\xB5m/\xC2\xB0" "C", Tone::neutral, "", false,
        with_prusa(busy(say(N_("Bed to 60\xC2\xB0""C, homing, nozzle cleaning\n%d%%, about %d min left"), 0, minutes_to_go(10, 0)), expansion_lines, 0), false)));
    show("calib-dilatation-mesure", expansion(measured, "0.131 \xC2\xB5m/\xC2\xB0" "C", Tone::neutral, "", true,
        with_prusa(busy(say(N_("%d/%d: nozzle to %d\xC2\xB0""C, waiting until steady\n%d%%, about %d min left"), 3, 5, 260, 45, minutes_to_go(10, 45)), expansion_lines, 45), false)));
    show("calib-dilatation-fini", expansion(measured, "0.131 \xC2\xB5m/\xC2\xB0" "C", Tone::neutral, say(N_("Up/back %.1f \xC2\xB5m"), 1.2), true,
        with_prusa(foot(say(N_("Good: already applied.\nZ now follows this nozzle. The saved bed mesh is cleared.")), expansion_lines, Tone::ok), true)));
    show("calib-dilatation-coupee", expansion(measured, "0.131 \xC2\xB5m/\xC2\xB0" "C", Tone::neutral, say(N_("Up/back %.1f \xC2\xB5m"), 1.2), true,
        with_prusa(foot(say(N_("Saved, but not used.\nTurn on \"Nozzle expansion\" in Settings. The saved bed mesh is cleared.")), expansion_lines, Tone::warning), true)));
    show("calib-dilatation-echec", expansion(measured, "0.188 \xC2\xB5m/\xC2\xB0" "C", Tone::warning, say(N_("Spread %.1f \xC2\xB5m"), 9.4), true,
        with_prusa(foot(say(N_("Not reliable: measure again.\nProbes too far apart: clean the nozzle tip and the bed first.")), expansion_lines, Tone::warning), false)));
}

// ---- Accélération du filament ----

EJumpModel e_jump(bool has, uint8_t done, MeasureFoot f) {
    EJumpModel m { .chrome = chrome_of(say(N_("Slot %d \xC2\xB7 Accel."), 2), 2), .range = ui::raw("5-40 mm/s"), .bar_count = 8, .stepped = done > 0, .foot = f };
    m.measured = has;
    m.values = { {
        { .label = ui::tr(N_("Safe jump")), .value = has ? ui::raw("12.5 mm/s") : ui::tr(N_("Not measured")) },
        { .label = ui::tr(N_("Max filament accel.")), .value = ui::raw("1250 mm/s\xC2\xB2") },
        { .label = ui::tr(N_("Line accel. (est.)")), .value = ui::raw("6800 mm/s\xC2\xB2") },
    } };
    const Tone tones[] = { Tone::ok, Tone::ok, Tone::ok, Tone::ok, Tone::warning, Tone::danger, Tone::danger, Tone::danger };
    for (uint8_t i = 0; i < m.bar_count; ++i) {
        m.bars[i] = { uint8_t(12 * (i + 1)), i < done ? tones[i] : Tone::neutral };
    }
    m.saved = has ? 40 : -1;
    return m;
}

void e_jumps() {
    show<EJumpModel, draw_e_jump>("calib-acceleration-filament", e_jump(false, 0,
        with_prusa(foot(say(N_("Faster prints, not finer ones. For a fine part, stay on the Prusa value. Measure: jumps at the purge spot, ~60 mm, 1 min.")), e_jump_lines), false)));
    show<EJumpModel, draw_e_jump>("calib-acceleration-filament-mesure", e_jump(false, 3, with_prusa(busy(say(N_("Extruder jump %s mm/s (%d/%d)"), "15.0", 3, 8), e_jump_lines, 37), false)));
    show<EJumpModel, draw_e_jump>("calib-acceleration-filament-fini", e_jump(true, 8,
        with_prusa(foot(say(N_("Good: used for the next prints.\nSafe jump %s mm/s. Remove the purged filament."), "12.5"), e_jump_lines, Tone::ok), true)));
    EJumpModel bad = e_jump(false, 1, with_prusa(foot(say(N_("Nothing saved: stalls from the first step.\nCheck the extruder, then start again.")), e_jump_lines, Tone::danger), false));
    bad.bars[0].tone = Tone::danger;
    show<EJumpModel, draw_e_jump>("calib-acceleration-filament-echec", bad);
    EJumpModel empty = e_jump(false, 0, with_prusa(foot(say(N_("This spool is not in the nozzle.\nLoad it to measure it.")), e_jump_lines, Tone::warning), false));
    empty.foot.enabled = 0;
    show<EJumpModel, draw_e_jump>("calib-acceleration-filament-vide", empty);
}

// ---- Vitesses critiques ----

SpeedModel speed(uint8_t done, bool critical, MeasureFoot f) {
    SpeedModel m { .chrome = chrome_of(N_("Critical speeds")), .bar_count = 13, .curve = done > 0, .foot = f };
    for (uint8_t a = 0; a < 2; ++a) {
        SpeedModel::Axis &axis = m.axes[a];
        axis.title = ui::tr(a ? N_("Y axis") : N_("X axis"));
        axis.note = ui::raw("20-80 mm/s");
        if (done == 13) {
            axis.note = ui::raw(critical && a == 0 ? say(N_("Avoid: %s mm/s"), "35, 40") : say(N_("No critical speed")));
            axis.note_tone = critical && a == 0 ? Tone::accent : Tone::neutral;
        }
        for (uint8_t i = 0; i < m.bar_count; ++i) {
            const bool peak = critical && a == 0 && (i == 3 || i == 4);
            axis.bars[i] = { uint8_t(a == 1 && done < 13 ? 0 : (peak ? 90 : 20 + (i * 7) % 30)), peak ? Tone::accent : Tone::neutral };
            if (i >= done && a == 0) {
                axis.bars[i].percent = 0;
            }
        }
    }
    return m;
}

void speeds() {
    show<SpeedModel, draw_speed>("calib-vitesses", speed(0, false, with_start(foot(say(N_("Attach the accelerometer to the nozzle.\nThen Start: X and Y, about 2 min.")), speed_lines))));
    show<SpeedModel, draw_speed>("calib-vitesses-mesure", speed(7, false, with_start(busy(say(N_("Measuring %c axis\n%d%%, about %d min left"), 'X', 27, minutes_to_go(2, 27)), speed_lines, 27))));
    show<SpeedModel, draw_speed>("calib-vitesses-fini", speed(13, true,
        with_start(foot(say(N_("Colored bars: speeds to avoid.\nDo not choose them in the slicer. Above %d mm/s, the measurement is less sure."), 50), speed_lines, Tone::ok))));
    show<SpeedModel, draw_speed>("calib-vitesses-bon", speed(13, false,
        with_start(foot(say(N_("Good: no critical speed.\nChecked up to %d mm/s, the limit of the accelerometer."), 50), speed_lines, Tone::ok))));
    show<SpeedModel, draw_speed>("calib-vitesses-echec", speed(0, false, with_start(foot(say(N_("Nozzle too hot.\nWait until it is below 50°C, then start again.")), speed_lines, Tone::warning))));
}

// ---- MPC ----

MpcModel mpc(int8_t current, bool failed, MeasureFoot f) {
    using Mark = ui::StepSpec::Mark;
    MpcModel m { .chrome = chrome_of(N_("Nozzle heating")), .temp = ui::raw("143 \xC2\xB0" "C"), .foot = f };
    m.foot.buttons[0] = action_button(f.busy, N_("Start"), &img::print_16x16);
    const char *texts[] = { N_("Cooling"), N_("Free heating"), N_("Measuring losses (fan)"), N_("Computing the model") };
    for (int8_t i = 0; i < 4; ++i) {
        m.steps[i] = { ui::tr(texts[i]), i < current ? Mark::done : i == current ? (failed ? Mark::failed : Mark::current) : Mark::todo };
    }
    return m;
}

void mpcs() {
    show<MpcModel, draw_mpc>("calib-mpc", mpc(-1, false, foot(say(N_("Makes the nozzle temperature steadier. Keep the bed clear; the fan runs at times. About 12 min.")), mpc_lines)));
    show<MpcModel, draw_mpc>("calib-mpc-mesure", mpc(1, false, busy(say(N_("Keep the bed clear\n%d%%, about %d min left"), 45, minutes_to_go(12, 45)), mpc_lines, 45)));
    show<MpcModel, draw_mpc>("calib-mpc-fini", mpc(4, false, foot(say(N_("Good: model saved.\nTo use it, choose MPC under \"Control\".")), mpc_lines, Tone::ok)));
    show<MpcModel, draw_mpc>("calib-mpc-echec", mpc(2, true, foot(say(N_("The temperature does not settle.\nKeep drafts away, then start again.")), mpc_lines, Tone::danger)));
}

// ---- Essai de collision ----

HitModel hit(const char *force, const char *hits, const char *time, MeasureFoot f) {
    HitModel m { .chrome = chrome_of(N_("Hit test")), .foot = f };
    m.info = ui::raw(keep(say(N_("Bed lowered, nozzle cold: tap the nozzle tip upward %d times, sharply, 1 s apart, with a wooden stick."), 3), hit_info_lines));
    m.values = { {
        { .label = ui::tr(N_("Force")), .value = ui::raw(force), .sub = ui::raw(say(N_("needs %d g"), 400)), .big = true },
        { .label = ui::tr(N_("Hits")), .value = ui::raw(hits), .big = true },
        { .label = ui::tr(N_("Time left")), .value = ui::raw(time), .big = true },
    } };
    return m;
}

void hits() {
    MeasureFoot f = with_start(foot(say(N_("Tap under the nozzle now.")), hit_lines));
    f.enabled = 0;
    show<HitModel, draw_hit>("calib-collision-mesure", hit("120 g", "1/3", "42 s", f));
    show<HitModel, draw_hit>("calib-collision-fini", hit("--", "3/3", "--", with_start(foot(say(N_("Good: the collision guard works.")), hit_lines, Tone::ok))));
    show<HitModel, draw_hit>("calib-collision-echec", hit("--", "0/3", "--",
        with_start(foot(say(N_("No hit strong enough.\nStrongest: %d g. Start again, tap harder."), 310), hit_lines, Tone::warning))));
}

// ---- PA ----

using PaPage = Page<PaModel, draw_pa>;

PaPage pa(const char *k, const char *sub, const char *alert, bool curve, bool sure, MeasureFoot f) {
    PaPage p { .m = { .chrome = chrome_of(say(N_("Slot %d \xC2\xB7 PA value"), 2), 2), .foot = f } };
    const bool has = *k;
    p.m.lit = true;
    p.m.value = { .label = ui::raw("PLA Prusament"), .value = has ? ui::raw(k) : ui::tr(N_("To measure")), .sub = ui::raw(sub), .tone = has ? Tone::neutral : Tone::warning, .big = true };
    p.m.alert = ui::tr(alert);
    p.m.curve = curve;
    p.m.k = { ui::raw("0.0200"), ui::raw(keep(std::string("K 0.0350 ") + say(N_("best value")))), ui::raw("0.0500") };
    p.m.waves = 0b111;
    p.m.toggles = { {
        { .label = ui::tr(N_("Printer PA")), .accessory = ui::Accessory::toggle_on },
        { .label = ui::tr(N_("Short test")) },
        { .label = ui::tr(N_("Pick a line")), .look = curve && !sure ? ui::Look::warning : ui::Look::raised },
    } };
    p.m.toggles_enabled = f.busy ? 0b001 : curve ? 0b111 : 0b011;
    p.m.foot.buttons = { action_button(f.busy, N_("Start"), &img::print_16x16), { .label = ui::tr(N_("Min. temperature")) }, { .label = ui::tr(N_("Forget this PA")), .look = ui::Look::outline } };
    p.m.foot.enabled = has && !f.busy ? 0b111 : 0b011;
    if (curve) {
        p.curves.push_back({ pa_curve(), &style::curve_blue, 0.3f, 0.1f, 0.5f });
        p.curves.push_back({ pa_curve(), &style::danger, 0.3f, 0.15f, 0.75f });
        p.curves.push_back({ pa_curve(), &style::curve_green, 0.3f, 0.12f, 0.6f });
    }
    return p;
}

void pas() {
    show("calib-pa", pa("", "", "", false, false, foot(say(N_("Prints one test line per K at the bed front.")), pa_lines)));
    show("calib-pa-mesure", pa("", "", "", false, false, busy(say(N_("Line %d/%d: K = %s"), 3, 8, "0.0300"), pa_lines, 37)));
    show("calib-pa-fini", pa("0.0350", say(N_("Reliable: %d%%"), 87), "", true, true, foot(say(N_("%s\nK = %s. Curves on the USB drive."), say(N_("Good: used for the next prints.")), "0.0350"), pa_lines, Tone::ok)));
    show("calib-pa-inutilise", pa("0.0350", say(N_("Reliable: %d%%"), 87), "", true, true, foot(say(N_("%s\nK = %s. Curves on the USB drive."), say(N_("Good, but not used: Printer PA is off.")), "0.0350"), pa_lines, Tone::warning)));
    show("calib-pa-peu-sur", pa("0.0350", say(N_("Unsure: %d%%"), 41), N_("Slicer PA used"), true, false, foot(say(N_("%s\nK = %s. Curves on the USB drive."), say(N_("Unsure: not used. Pick a line.")), "0.0350"), pa_lines, Tone::warning)));
    show("calib-pa-echec", pa("", "", "", true, false, foot(say(N_("Unsure result (K = %s).\nPick the best line by eye."), "0.0610"), pa_lines, Tone::warning)));
    show("calib-pa-perime", pa("", "", "", false, false, foot(say(N_("Nozzle or filament changed: measure again.")), pa_lines, Tone::warning)));

    PaLinesModel l { .chrome = chrome_of(say(N_("Slot %d \xC2\xB7 Best line"), 2), 2), .count = 15, .saved = 6 };
    l.help = ui::raw(keep(say(N_("Line 1 is at the front; count the ticks right of each line (long tick = 5). Pick the line with the most even width.")), pa_help_lines));
    static std::array<std::array<char, 20>, 15> texts;
    for (uint8_t i = 0; i < l.count; ++i) {
        snprintf(texts[i].data(), texts[i].size(), "%u\nK %.4f", unsigned(i + 1), 0.005 * (i + 1));
        l.lines[i] = ui::raw(texts[i].data());
    }
    l.chrome.focus = tag_body + 6;
    show<PaLinesModel, draw_pa_lines>("calib-pa-lignes", l);
}

// ---- Assistant ----

using Mark = AssistantModel::Mark;

/// Un texte du code mis en forme comme l'écran, dans la langue du banc
template <class... Args>
std::string said(const char *msgid, Args... args) {
    char format[240], out[240];
    ui::translate(msgid).copyToRAM(format, sizeof(format));
    std::snprintf(out, sizeof(out), format, args...);
    return out;
}

/// Les tests de l'écran, dans son ordre ; quick : la calibration rapide (les cinq essentielles). marks : une lettre par test
/// (- sans objet, o à faire, O coché, r en cours, k fait, K fait et coché, x échoué, s sauté, m à la main) ; result : la 2e ligne
/// dit où il en est
AssistantModel assistant(bool quick, const char *marks, std::string info, bool result = false, uint8_t page = 0) {
    struct T {
        const char *name, *sub;
        bool essential;
    };
    static constexpr T tests[] = {
        { N_("Accelerometer"), N_("Flat and firm"), true }, { N_("Motor vibration"), "Phase stepping", true }, { N_("Ringing on prints"), "Input shaper", true },
        { N_("Axis damping"), N_("How fast it stops"), false }, { N_("Critical speeds"), N_("Those that vibrate"), false }, { N_("Max acceleration"), N_("Useful in X and Y"), false },
        { N_("Filter check"), N_("After input shaper"), false }, { N_("Nozzle heating"), N_("MPC model"), true }, { N_("MMU tube length"), N_("Front PTFE"), true },
        { N_("Nozzle expansion"), N_("Exact height when hot"), false }, { N_("PA, per spool"), N_("Sharp corners"), false }, { N_("Min temperature"), N_("Per spool"), false },
        { N_("Squareness"), N_("To do by hand"), false }, { N_("Fans"), N_("Start and vibration"), false }, { N_("Filament acceleration"), N_("To do by hand"), false }, { N_("MMU speed"), N_("To do by hand"), false },
    };
    AssistantModel m { .chrome = chrome_of("Calibration") };
    std::vector<AssistantModel::Tile> all;
    for (const T &t : tests) {
        if (quick && !t.essential) {
            continue;
        }
        const char k = marks[all.size()];
        const Mark mark = k == 'o' || k == 'O' ? Mark::todo : k == 'r' ? Mark::running : k == 'k' || k == 'K' ? Mark::done : k == 'x' ? Mark::failed : k == 's' ? Mark::skipped : k == 'm' ? Mark::manual : Mark::none;
        const char *const state = k == 'o' ? N_("Coming next") : k == 'r' ? keep(said(N_("In progress")) + " \xC2\xB7 54 %") : k == 'k' ? N_("Passed") : k == 'x' ? N_("Failed: see why") : k == 's' ? N_("Skipped") : t.sub;
        const char *const sub = k == '-' ? N_("Not needed here") : result ? state : t.sub;
        for (const char *words : { t.name, t.sub, state }) {
            CHECK(text::width(said(words)) <= assistant_text(assistant_tile(0, AssistantModel::cells, 1)).Width());
        }
        all.push_back({ ui::tr(t.name), k == 'r' ? ui::raw(sub) : ui::tr(sub), mark, k == 'O' || k == 'K' });
    }
    m.page = page;
    m.pages = assistant_pages(all.size());
    m.info = ui::raw(keep(info, assistant_info_lines(m.pages), style::page.Width()));
    const size_t first = page * AssistantModel::cells;
    m.tile_count = uint8_t(std::min<size_t>(all.size() - first, AssistantModel::cells));
    std::copy_n(all.begin() + first, m.tile_count, m.tiles.begin());
    return m;
}

/// Une consigne « Titre\n1. Geste… » de l'écran
AssistantModel guide_text(style::Tone tone, const std::string &words) {
    static std::array<std::array<char, 240>, 8> texts;
    static size_t next = 0;
    std::span<char> text = texts[next++ % texts.size()];
    AssistantModel m { .chrome = chrome_of("Calibration"), .tone = tone, .wide = true };
    std::snprintf(text.data(), text.size(), "%s", words.c_str());
    char *const body = std::strchr(text.data(), '\n');
    REQUIRE(body);
    *body = '\0';
    m.title_lines = uint8_t(text::wrap(text.data(), note_w, assistant_title_lines, '\n', style::font_title));
    m.title = ui::raw(text.data());
    m.info = ui::raw(body + 1);
    m.chrome.focus = tag_foot;
    return m;
}

template <class... Args>
AssistantModel guide(style::Tone tone, const char *msgid, Args... args) {
    return guide_text(tone, said(msgid, args...));
}

void foot(AssistantModel &m, const char *a, const char *b, const char *c, ui::Look c_look = ui::Look::outline) {
    const char *const labels[] = { a, b, c };
    const ui::Look looks[] = { ui::Look::primary, ui::Look::raised, c_look };
    for (uint8_t i = 0; i < 3; ++i) {
        m.foot.buttons[i] = labels[i] ? ui::ButtonSpec { .label = ui::tr(labels[i]), .icon = labels[i] == std::string_view("Start") ? &img::print_16x16 : nullptr, .look = looks[i] } : ui::ButtonSpec {};
    }
}

/// La série en cours, dans le pied
void status(AssistantModel &m, int step, int count, int8_t percent, int minutes) {
    m.foot.note = ui::raw(keep(said(N_("Test %d of %d"), step, count) + "\n" + said(N_("About %d min left"), minutes)));
    m.foot.busy = true;
    m.foot.percent = percent;
}

void assistants() {
    const auto draw = show<AssistantModel, draw_assistant>;
    const std::string dot = " \xC2\xB7 ";
    // Calibration rapide
    AssistantModel m = assistant(true, "OkOOO", said(N_("Tests to do: %d, about %d min"), 4, 22) + "\n" + said(N_("You will clip the accelerometer on, then remove it.")));
    foot(m, N_("Start"), nullptr, N_("Close"));
    m.chrome.focus = tag_foot;
    draw("calib-assistant", m);
    m.chrome.focus = tag_body + 1; // sous le doigt : comme sous la molette
    draw("calib-assistant-doigt", m);
    m = assistant(true, "kkkkk", said(N_("Everything is done. Touch a test to redo it.")));
    foot(m, N_("Start"), nullptr, N_("Close"));
    m.foot.enabled = 0b110;
    draw("calib-assistant-tout-fait", m);
    m = assistant(true, "kkroo", said(N_("Axis %c: sweep around the resonance"), 'X') + "\n" + said(N_("Stay close: the accelerometer comes off after this.")), true);
    foot(m, nullptr, N_("Skip this test"), N_("Stop everything"), ui::Look::danger);
    status(m, 3, 5, 51, 18);
    m.chrome.focus = tag_foot + 2;
    draw("calib-assistant-serie", m);
    m = assistant(true, "kkkxs", said(N_("Finished.")) + " " + said(N_("Passed: %d"), 3) + dot + said(N_("Failed: %d"), 1) + dot + said(N_("Skipped: %d"), 1) + "\n" + said(N_("Touch a test to see its numbers.")), true);
    foot(m, N_("Redo the failed ones"), N_("See the summary"), N_("Close"));
    m.chrome.focus = tag_foot + 2;
    draw("calib-assistant-bilan", m);
    // Toutes les calibrations, par série
    for (uint8_t page = 0; page < 3; ++page) {
        m = assistant(false, "kkkOOkOkkOOKmkm-", said(N_("Cold: %d, ~%d min \xC2\xB7 Hot: %d, ~%d min"), 3, 7, 3, 40), false, page);
        foot(m, N_("Start all"), N_("Run cold tests"), N_("Run hot tests"), ui::Look::raised);
        m.chrome.focus = page ? tag_body + AssistantModel::cells : tag_foot;
        const std::string name = "calib-assistant-page-" + std::to_string(page + 1);
        draw(name.c_str(), m);
    }
    m = assistant(false, "kkkrook--------m", said(N_("Axis %c: short moves with its filter"), 'X'), true);
    foot(m, nullptr, N_("Skip this test"), N_("Stop everything"), ui::Look::danger);
    status(m, 4, 7, 50, 8);
    m.chrome.focus = tag_body + 3;
    draw("calib-assistant-serie-toutes", m);
    // Les consignes, dans l'ordre des gestes
    m = guide(Tone::neutral, N_("Do you have the accelerometer?\nIt is the sensor of the input shaper kit.\nIt is clipped on the nozzle only during its tests.\nWithout it, its tests are not done."));
    foot(m, N_("I have it"), N_("I don't have it"), N_("Cancel"));
    draw("calib-assistant-consigne-1-capteur", m);
    m = guide(Tone::neutral, N_("The nozzle is cooling: %d\xC2\xB0""C\nWait until it is below 40\xC2\xB0""C.\nThe fan helps it.\nYou attach the accelerometer after that."), 128);
    foot(m, N_("Continue"), nullptr, N_("Cancel"));
    m.foot.enabled = 0b110;
    m.chrome.focus = tag_foot + 2;
    draw("calib-assistant-consigne-2-refroidir", m);
    m = guide(Tone::neutral, N_("Attach the accelerometer\n1. Clip it on the nozzle, flat and firm.\n2. Plug its cable into the board."));
    foot(m, N_("It's attached"), N_("Skip its tests"), N_("Cancel"));
    draw("calib-assistant-consigne-3-fixer", m);
    // accelerometer_fault() : muet, faux contact, relevés manqués
    m = guide(Tone::warning, N_("The accelerometer does not answer\n1. Check its cable and its connectors.\n2. Put tape on the back of its board: it must not touch the nozzle."));
    foot(m, N_("It's attached"), N_("Skip its tests"), N_("Cancel"));
    draw("calib-assistant-consigne-4-muet", m);
    m = guide_text(Tone::warning, said(N_("Loose contact of the accelerometer\nIt answered %d times out of %d.\n1. Unplug its connectors, then plug them back in.\n2. Put tape on the back of its board: it must not touch the nozzle."), 143, 200));
    foot(m, N_("It's attached"), N_("Skip its tests"), N_("Cancel"));
    draw("calib-assistant-consigne-4-faux-contact", m);
    m = guide(Tone::warning, N_("The accelerometer answers well\nThe printer missed some readings. The cable looks good.\nTry again."));
    foot(m, N_("It's attached"), N_("Skip its tests"), N_("Cancel"));
    draw("calib-assistant-consigne-4-releves", m);
    m = guide_text(Tone::neutral, said(N_("Remove the accelerometer")) + "\n1. " + said(N_("Take it off the nozzle.")) + "\n2. " + said(N_("Put the silicone sock back on the nozzle.")) + "\n3. " + said(N_("Empty and clean the bed.")) + "\n" + said(N_("The nozzle heats only after that.")));
    foot(m, N_("It's done"), nullptr, nullptr);
    draw("calib-assistant-consigne-7-retirer", m);
    m = guide(Tone::warning, N_("The bed is full\nCareful: the nozzle and the bed are hot.\n1. Remove the test prints.\n2. Put the clean sheet back."));
    foot(m, N_("It's done"), nullptr, N_("Stop everything"), ui::Look::danger);
    draw("calib-assistant-consigne-6-plein", m);
    m = guide(Tone::neutral, N_("Empty the bed\n1. Remove everything from it.\n2. Check that it is clean.\nEach test prints in its own place on it."));
    foot(m, N_("It's done"), nullptr, N_("Cancel"));
    draw("calib-assistant-consigne-5-plateau", m);
}

} // namespace

TEST_CASE("od3d calibrations: assistant pages") {
    CHECK(assistant_pages(0) == 1);
    CHECK(assistant_pages(6) == 1);
    CHECK(assistant_pages(7) == 2);
    CHECK(assistant_pages(16) == 3);
    // Toutes les cases, de 1 à 6 tests, au-dessus du pied et assez hautes pour le doigt et deux lignes ; la dernière finit la rangée
    for (uint8_t count = 1; count <= AssistantModel::cells; ++count) {
        for (const uint8_t pages : { 1, 3 }) {
            const Rect16 last = assistant_tile(count - 1, count, pages);
            CHECK(last.Height() >= 42);
            CHECK(last.Bottom() < foot_button(0).Top());
            CHECK(last.Right() == style::page.Right());
        }
    }
}

TEST_CASE("od3d calibrations: minutes left") {
    CHECK(minutes_to_go(4, 0) == 4);
    CHECK(minutes_to_go(4, 60) == 2); // 1,6 min : vers le haut
    CHECK(minutes_to_go(10, 100) == 1); // jamais « 0 min » tant que la mesure tourne
    CHECK(minutes_to_go(12, 250) == 1);
}

TEST_CASE("od3d calibrations: wrap") {
    char a[] = "un deux trois quatre";
    CHECK(text::wrap(a, text::width("un deux"), 3) == 3);
    CHECK(std::string(a) == "un deux\ntrois\nquatre");
    char b[] = "un deux trois quatre";
    CHECK(text::wrap(b, text::width("un deux"), 2) == 2); // la dernière ligne garde la suite
    CHECK(std::string(b) == "un deux\ntrois quatre");
    char c[] = "\xC3\xA9t\xC3\xA9 \xC3\xA9t\xC3\xA9";
    CHECK(text::wrap(c, text::width(c), 2) == 1);
    char d[] = "abcdefghijkl mn";
    CHECK(text::wrap(d, text::width("abcde"), 3) == 2); // un mot trop long reste entier
    CHECK(std::string(d) == "abcdefghijkl\nmn");
    char e[] = "ab\ncd ef";
    CHECK(text::wrap(e, text::width("cd ef"), 3) == 2);
}

TEST_CASE("od3d banc: calibrations (T107)") {
    fans();
    dampings();
    shapers();
    expansions();
    e_jumps();
    speeds();
    mpcs();
    hits();
    pas();
    assistants();
}
