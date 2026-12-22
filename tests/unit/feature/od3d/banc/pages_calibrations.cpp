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
const char *keep(std::string s, uint8_t lines = 3) {
    static std::vector<std::unique_ptr<std::string>> kept;
    kept.push_back(std::make_unique<std::string>(std::move(s)));
    std::string &t = *kept.back();
    text::wrap(t.data(), note_chars, lines);
    return t.c_str();
}

/// Le vrai texte de l'écran : msgid traduit, puis ses valeurs
template <class... Args>
const char *say(const char *msgid, Args... args) {
    char format[256], out[256];
    ui::translate(msgid).copyToRAM(format, sizeof(format));
    if constexpr (sizeof...(Args) == 0) {
        return keep(format, 255);
    } else {
        snprintf(out, sizeof(out), format, args...);
        return keep(out, 255);
    }
}

MeasureFoot foot(const char *text, uint8_t lines, Tone tone = Tone::neutral) {
    return MeasureFoot { .note = ui::raw(keep(text, lines)), .tone = tone, .lines = lines };
}

MeasureFoot busy(const char *text, uint8_t lines, int8_t percent) {
    return MeasureFoot { .note = ui::raw(keep(text, lines > 1 ? lines - 1 : 1)), .busy = true, .percent = percent, .lines = lines };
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
    FanPage p { .m = { .chrome = chrome_of(N_("Print fan response")), .rise = ui::raw(rise), .lead = ui::raw(lead), .rpm = ui::raw(rpm), .range = ui::raw("0-8 s"), .curve = done > 0, .foot = f } };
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
    f.buttons[2] = { .label = ui::tr(N_("Prusa value")), .icon = &img::arrow_left_16x16, .look = ui::Look::outline };
    f.enabled = active ? 0b101 : 0b001;
    return f;
}

void fans() {
    show("calib-ventilateur", fan("--", "0.4 s", "", with_start(foot(say(N_("Print fan started at full speed, no filament or heating (about 8 s). Sets the fan lead.")), fan_lines)), 0));
    show("calib-ventilateur-mesure", fan("--", "0.4 s", "", with_start(busy(say(N_("Measuring the print fan... %d%%"), 45), fan_lines, 45)), 0.45f));
    show("calib-ventilateur-fini", fan("0.42 s", "0.7 s", "6850 RPM", with_start(foot(say(N_("Good: already applied.\nFan lead: from %s to %s."), "0.4 s", "0.7 s"), fan_lines, Tone::ok)), 1));
    show("calib-ventilateur-echec", fan("--", "0.4 s", "", with_start(foot(say(N_("No fan speed read: fan lead unchanged.\nCheck that the fan turns, then start again.")), fan_lines, Tone::danger)), 0));
}

// ---- Amortissement ----

using DampingPage = Page<DampingModel, draw_damping>;

DampingPage damping(bool measured, MeasureFoot f, bool y = true) {
    DampingPage p { .m = { .chrome = chrome_of(N_("Axis damping")), .range = ui::raw("5-150 Hz"), .curve = measured, .foot = f } };
    const char *good = say(N_("passes"));
    p.m.axes = { {
        { .label = ui::raw(measured ? keep(std::string(say(N_("X axis"))) + " \xC2\xB7 48.0 Hz") : say(N_("X axis"))), .value = ui::raw(measured ? "0.082" : "--"), .sub = ui::raw(measured ? good : ""), .big = true },
        { .label = ui::raw(measured && y ? keep(std::string(say(N_("Y axis"))) + " \xC2\xB7 41.0 Hz") : say(N_("Y axis"))), .value = ui::raw(measured && y ? "0.095" : "--"), .sub = ui::raw(measured && y ? good : ""), .big = true },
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
        f.buttons[1] = { .label = ui::tr(N_("Apply")), .icon = &img::ok_16x16 };
        f.next = 1;
        f.enabled = enabled;
        return f;
    };
    show("calib-amortissement", damping(false, buttons(foot(say(N_("Attach the accelerometer to the nozzle, then Start (X and Y, about 4 min).")), damping_lines), 0b001)));
    show("calib-amortissement-origine", damping(false, buttons(foot("D\xC3\xA9marrer prend d'abord l'origine : acc\xC3\xA9l\xC3\xA9rom\xC3\xA8tre pas encore sur la buse (retirez-le s'il y est).", damping_lines), 0b001)));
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
    DampingPage p = damping(true, with_start(busy(say(N_("Measuring %c axis... %d%%"), 'Y', 40), damping_lines, 40)));
    p.m.chrome = chrome_of("Input Shaper");
    p.m.range = ui::raw("30-99 Hz");
    p.m.axes = { {
        { .label = ui::tr(N_("X axis")), .value = ui::raw("MZV 62.2 Hz"), .sub = ui::raw(""), .big = true },
        { .label = ui::tr(N_("Y axis")), .value = ui::raw("MZV 46.8 Hz"), .sub = ui::raw(""), .big = true },
    } };
    p.m.foot.buttons[2] = { .label = ui::tr(N_("Close")), .look = ui::Look::outline };
    show("calib-input-shaper-mesure", p);
    auto buttons = p.m.foot.buttons;
    buttons[0] = {}; // plus rien à annuler
    p.m.foot = foot(say(N_("Good: already applied.\nVibrations vs before (estimated):\nX %+d%%, Y %+d%%"), -77, -84), damping_lines, Tone::ok);
    p.m.foot.buttons = buttons;
    p.m.axes[0].value = ui::raw("MZV 59.6 Hz");
    p.m.axes[0].sub = ui::raw(keep(std::string(say(N_("before"))) + " MZV 62.2 Hz"));
    p.m.axes[1].value = ui::raw("MZV 47.0 Hz");
    p.m.axes[1].sub = ui::raw(keep(std::string(say(N_("before"))) + " MZV 46.8 Hz"));
    show("calib-input-shaper-fini", p);
}

// ---- Dilatation de la buse ----

using ExpansionPage = Page<ExpansionModel, draw_expansion>;

/// La vraie courbe : une droite qui monte et ses paliers ; ici la droite seule
ExpansionPage expansion(const char *title, const char *slope, Tone tone, const char *spread, bool curve, MeasureFoot f) {
    ExpansionPage p { .m = { .chrome = chrome_of(N_("Nozzle expansion")), .curve = curve, .foot = f } };
    p.m.slope = { .label = ui::raw(title), .value = ui::raw(slope), .sub = ui::raw("Prusa 0.120 um/\xC2\xB0" "C"), .tone = tone, .big = true };
    p.m.at_250 = ui::raw(say(N_("250\xC2\xB0""C: %+.1f um"), curve ? 0.9 : 0.0));
    p.m.spread = ui::raw(spread);
    if (curve) {
        p.curves.push_back({ expansion_chart(), &style::text_strong, 0.5f, 2.f, 0.5f });
    }
    return p;
}

void expansions() {
    const char *measured = say(N_("Measured"));
    show("calib-dilatation", expansion(say(N_("Prusa value")), "0.120 um/\xC2\xB0" "C", Tone::neutral, "", false,
        with_prusa(foot(say(N_("Empty nozzle, clear bed. Center probed 170-260\xC2\xB0""C and back, cleaned on the way up, ~10 min.")), expansion_lines), false)));
    show("calib-dilatation-debut", expansion(say(N_("Prusa value")), "0.120 um/\xC2\xB0" "C", Tone::neutral, "", false,
        with_prusa(busy(say(N_("Bed to 60\xC2\xB0""C, homing, nozzle cleaning\n%d%%, about %d min left"), 0, minutes_to_go(10, 0)), expansion_lines, 0), false)));
    show("calib-dilatation-mesure", expansion(measured, "0.131 um/\xC2\xB0" "C", Tone::neutral, "", true,
        with_prusa(busy(say(N_("%d/%d: nozzle to %d\xC2\xB0""C, waiting until steady\n%d%%, about %d min left"), 3, 5, 260, 45, minutes_to_go(10, 45)), expansion_lines, 45), false)));
    show("calib-dilatation-fini", expansion(measured, "0.131 um/\xC2\xB0" "C", Tone::neutral, say(N_("Up/back %.1f um"), 1.2), true,
        with_prusa(foot(say(N_("Good: already applied.\nZ now follows this nozzle. The saved bed mesh is cleared.")), expansion_lines, Tone::ok), true)));
    show("calib-dilatation-coupee", expansion(measured, "0.131 um/\xC2\xB0" "C", Tone::neutral, say(N_("Up/back %.1f um"), 1.2), true,
        with_prusa(foot(say(N_("Saved, but not used.\nTurn on \"Nozzle expansion\" in Settings. The saved bed mesh is cleared.")), expansion_lines, Tone::warning), true)));
    show("calib-dilatation-echec", expansion(measured, "0.188 um/\xC2\xB0" "C", Tone::warning, say(N_("Spread %.1f um"), 9.4), true,
        with_prusa(foot(say(N_("Not reliable: measure again.\nProbes too far apart: clean the nozzle tip and the bed first.")), expansion_lines, Tone::warning), false)));
}

// ---- Accélération du filament ----

EJumpModel e_jump(bool has, uint8_t done, MeasureFoot f) {
    EJumpModel m { .chrome = chrome_of(say(N_("Slot %d \xC2\xB7 Accel."), 2), 2), .range = ui::raw("5-40 mm/s"), .bar_count = 8, .stepped = done > 0, .foot = f };
    m.measured = has;
    m.values = { {
        { .label = ui::tr(N_("Safe jump")), .value = has ? ui::raw("12.5 mm/s") : ui::tr(N_("Not measured")) },
        { .label = ui::tr(N_("Max filament accel.")), .value = ui::raw("1250 mm/s2") },
        { .label = ui::tr(N_("Line accel. (est.)")), .value = ui::raw("6800 mm/s2") },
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
    show<SpeedModel, draw_speed>("calib-vitesses", speed(0, false, with_start(foot(say(N_("Attach the accelerometer to the nozzle, then Start (X and Y, about 2 min).")), speed_lines))));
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
    MpcModel m { .chrome = chrome_of(N_("MPC calibration")), .temp = ui::raw("143 \xC2\xB0" "C"), .foot = f };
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
    show<HitModel, draw_hit>("calib-collision-fini", hit("--", "3/3", "--", with_start(foot(say(N_("Good: the collision guard works.\nHits seen: %d."), 3), hit_lines, Tone::ok))));
    show<HitModel, draw_hit>("calib-collision-echec", hit("--", "0/3", "--",
        with_start(foot(say(N_("No hit strong enough.\nStrongest %d g, %d g needed: start again, tap harder."), 310, 400), hit_lines, Tone::warning))));
}

// ---- PA ----

using PaPage = Page<PaModel, draw_pa>;

PaPage pa(const char *k, const char *sub, const char *alert, bool curve, bool sure, MeasureFoot f) {
    PaPage p { .m = { .chrome = chrome_of(say(N_("Slot %d \xC2\xB7 PA"), 2), 2), .foot = f } };
    const bool has = k[0] != '-';
    p.m.measured = has;
    p.m.value = { .label = ui::tr(N_("Pressure advance")), .value = ui::raw(k), .sub = ui::raw(sub), .big = true };
    p.m.spool = ui::raw("PLA Prusament");
    p.m.alert = ui::tr(alert);
    p.m.curve = curve;
    p.m.k = { ui::raw("0.0200"), ui::raw(keep(std::string("K 0.0350 ") + say(N_("best value")))), ui::raw("0.0500") };
    p.m.waves = 0b111;
    p.m.toggles = { {
        { .label = ui::tr(N_("Printer PA")), .accessory = ui::Accessory::toggle_on },
        { .label = ui::tr(N_("Shorter tests")) },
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
    const char *none = say(N_("Not measured"));
    show("calib-pa", pa("--", none, N_("PA to measure"), false, false, foot(say(N_("Prints one test line per K at the bed front.")), pa_lines)));
    show("calib-pa-mesure", pa("--", none, N_("PA to measure"), false, false, busy(say(N_("Line %d/%d: K = %s"), 3, 8, "0.0300"), pa_lines, 37)));
    show("calib-pa-fini", pa("0.0350", say(N_("Reliable: %d%%"), 87), "", true, true, foot(say(N_("%s\nK = %s. Curves on the USB drive."), say(N_("Good: used for the next prints.")), "0.0350"), pa_lines, Tone::ok)));
    show("calib-pa-inutilise", pa("0.0350", say(N_("Reliable: %d%%"), 87), "", true, true, foot(say(N_("%s\nK = %s. Curves on the USB drive."), say(N_("Good, but not used: Printer PA is off.")), "0.0350"), pa_lines, Tone::warning)));
    show("calib-pa-peu-sur", pa("0.0350", say(N_("Unsure: %d%%"), 41), N_("Slicer PA used"), true, false, foot(say(N_("%s\nK = %s. Curves on the USB drive."), say(N_("Unsure: not used. Pick a line.")), "0.0350"), pa_lines, Tone::warning)));
    show("calib-pa-echec", pa("--", none, N_("PA to measure"), true, false, foot(say(N_("Unsure result (K = %s).\nPick the best line by eye."), "0.0610"), pa_lines, Tone::warning)));
    show("calib-pa-perime", pa("--", say(N_("Other nozzle/type")), N_("PA to measure"), false, false, foot(say(N_("Nozzle or filament changed: measure again.")), pa_lines, Tone::warning)));

    PaLinesModel l { .chrome = chrome_of(say(N_("Slot %d \xC2\xB7 Best line"), 2), 2), .count = 15, .saved = 6 };
    l.help = ui::raw(keep(say(N_("Line 1 is at the front; count the ticks right of each line (long tick = 5). Pick the line with the most even width.")), pa_help_lines));
    static std::array<std::array<char, 20>, 15> texts;
    for (uint8_t i = 0; i < l.count; ++i) {
        snprintf(texts[i].data(), texts[i].size(), "%u: K %.4f", unsigned(i + 1), 0.005 * (i + 1));
        l.lines[i] = ui::raw(texts[i].data());
    }
    l.chrome.focus = tag_body + 6;
    show<PaLinesModel, draw_pa_lines>("calib-pa-lignes", l);
}

// ---- Assistant ----

AssistantModel assistant(uint8_t lines, const char *info, uint8_t page = 0) {
    AssistantModel m { .chrome = chrome_of("Calibration"), .info_lines = lines };
    m.info = ui::raw(keep(info, lines));
    struct T {
        const char *name;
        bool dot;
        Tone tone;
        bool failed, running;
    };
    const T tiles[] = {
        { "Input Shaper", true, Tone::ok, false, false }, { N_("Phase step"), true, Tone::ok, false, false }, { N_("Speeds"), true, Tone::accent, false, true },
        { N_("Damping"), true, Tone::accent, false, false }, { "MPC", true, Tone::danger, true, false }, { "PA", true, Tone::warning, false, false },
        { "D\xC3\xA9" "bit", true, Tone::neutral, false, false }, { N_("Min temp"), true, Tone::neutral, false, false }, { N_("XY skew"), true, Tone::warning, false, false },
        { N_("Front PTFE"), true, Tone::accent, false, false }, { N_("Fans"), true, Tone::ok, false, false }, { N_("Expansion"), true, Tone::accent, false, false },
        { N_("Fil. accel."), true, Tone::warning, false, false }, { N_("MMU speed"), false, Tone::neutral, false, false }, { N_("Max accel."), true, Tone::ok, false, false },
        { N_("Accel. mount"), true, Tone::ok, false, false }, { N_("Shaper check"), true, Tone::accent, false, false },
    };
    const size_t first = page * assistant_per_page(std::size(tiles));
    m.page = page;
    m.pages = assistant_pages(std::size(tiles));
    m.tile_count = uint8_t(std::min<size_t>(std::size(tiles) - first, assistant_per_page(std::size(tiles))));
    for (uint8_t i = 0; i < m.tile_count; ++i) {
        const T &t = tiles[first + i];
        m.tiles[i] = { ui::tr(t.name), t.tone, t.dot, t.failed, t.running, t.tone == Tone::accent, true }; // DESIGN-1 : cochée
    }
    return m;
}

void assistants() {
    AssistantModel m = assistant(1, "Calibrations essentielles : 9 tests, ~48 min");
    m.foot.buttons = { { { .label = ui::tr(N_("Start")), .look = ui::Look::primary }, {}, { .label = ui::tr(N_("Close")), .look = ui::Look::outline } } };
    m.chrome.focus = tag_foot;
    show<AssistantModel, draw_assistant>("calib-assistant", m);
    m.chrome.focus = tag_body + 4; // sous le doigt : comme sous la molette
    show<AssistantModel, draw_assistant>("calib-assistant-doigt", m);
    m = assistant(1, "Calibrations essentielles : 9 tests, ~48 min", 1);
    m.foot.buttons = { { { .label = ui::tr(N_("Start")), .look = ui::Look::primary }, {}, { .label = ui::tr(N_("Close")), .look = ui::Look::outline } } };
    m.chrome.focus = tag_body + assistant_turn;
    show<AssistantModel, draw_assistant>("calib-assistant-page-2", m);
    m = assistant(assistant_series_lines, "3/8 Vitesses 54% \xC2\xB7 ~12 min restantes\nAxe X : vibrations mesur\xC3\xA9"
                                          "es \xC3\xA0 chaque vitesse"); // CALIB-10
    for (auto &t : m.tiles) { // pendant la série : rien de coché, un anneau pour ce qui vient (audit du 22/12, n° 95)
        t.pending = t.dot == Tone::accent && !t.running;
        t.checked = false;
    }
    m.foot.buttons = { { {}, { .label = ui::tr(N_("Skip this test")) }, { .label = ui::tr(N_("Cancel")), .look = ui::Look::outline } } };
    m.chrome.focus = tag_body + 2;
    show<AssistantModel, draw_assistant>("calib-assistant-serie", m);
    m = assistant(assistant_wide_lines, "Fixez fermement l'acc\xC3\xA9l\xC3\xA9rom\xC3\xA8tre sur l'extrudeur et branchez-le sur la carte, puis Continuer.");
    m.foot.buttons = { { { .label = ui::tr(N_("Continue")), .look = ui::Look::primary }, { .label = ui::tr(N_("Skip")) }, { .label = ui::tr(N_("Cancel")), .look = ui::Look::outline } } };
    m.chrome.focus = tag_foot;
    show<AssistantModel, draw_assistant>("calib-assistant-consigne", m);
    m = assistant(1, "Termin\xC3\xA9 : 12 OK, 1 en \xC3\xA9" "chec, 2 pass\xC3\xA9s.");
    m.foot.buttons = { { {}, { .label = ui::tr(N_("Summary")) }, { .label = ui::tr(N_("Close")), .look = ui::Look::outline } } };
    m.chrome.focus = tag_body + 4;
    show<AssistantModel, draw_assistant>("calib-assistant-bilan", m);
}

} // namespace

TEST_CASE("od3d calibrations: assistant pages") {
    CHECK(assistant_pages(0) == 1);
    CHECK(assistant_pages(12) == 1); // une page pleine : toutes ses cases sont des tests
    CHECK(assistant_per_page(12) == 12);
    CHECK(assistant_pages(13) == 2);
    CHECK(assistant_per_page(13) == 11); // la dernière case tourne la page
    CHECK(assistant_pages(18) == 2);
    CHECK(assistant_pages(22) == 2);
    CHECK(assistant_pages(23) == 3);
    // Au doigt : 5 mm au moins, et la dernière case au-dessus du pied
    CHECK(assistant_tile(0).Height() >= 36);
    CHECK(assistant_tile(assistant_turn, assistant_series_lines).Bottom() < foot_button(0).Top());
}

TEST_CASE("od3d calibrations: minutes left") {
    CHECK(minutes_to_go(4, 0) == 4);
    CHECK(minutes_to_go(4, 60) == 2); // 1,6 min : vers le haut
    CHECK(minutes_to_go(10, 100) == 1); // jamais « 0 min » tant que la mesure tourne
    CHECK(minutes_to_go(12, 250) == 1);
}

TEST_CASE("od3d calibrations: wrap") {
    char a[] = "un deux trois quatre";
    CHECK(text::wrap(a, 9, 3) == 3);
    CHECK(std::string(a) == "un deux\ntrois\nquatre");
    char b[] = "un deux trois quatre";
    CHECK(text::wrap(b, 9, 2) == 2); // la dernière ligne garde la suite
    CHECK(std::string(b) == "un deux\ntrois quatre");
    char c[] = "\xC3\xA9t\xC3\xA9 \xC3\xA9t\xC3\xA9"; // 3 caractères chacun, sur 5 octets
    CHECK(text::wrap(c, 7, 2) == 1);
    char d[] = "abcdefghijkl mn";
    CHECK(text::wrap(d, 5, 3) == 2); // un mot trop long reste entier
    CHECK(std::string(d) == "abcdefghijkl\nmn");
    char e[] = "ab\ncd ef";
    CHECK(text::wrap(e, 5, 3) == 2);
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
