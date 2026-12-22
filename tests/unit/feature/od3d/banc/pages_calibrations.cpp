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
const char *keep(std::string s, uint8_t lines = 3, size_t columns = note_chars) {
    static std::vector<std::unique_ptr<std::string>> kept;
    kept.push_back(std::make_unique<std::string>(std::move(s)));
    std::string &t = *kept.back();
    text::wrap(t.data(), columns, lines);
    return t.c_str();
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
    FanPage p { .m = { .chrome = chrome_of(N_("Print fan response")), .rise = ui::raw(rise), .lead = ui::raw(lead), .rpm = ui::raw(rpm), .range = ui::raw("0-8 s"), .foot = f } };
    if (done > 0) {
        Rect16 r = fan_curve();
        r = Rect16(r.Left(), r.Top(), uint16_t(r.Width() * done), r.Height());
        p.curves.push_back({ r, &style::accent, 1.f, 0.4f, 0.8f, true });
    }
    return p;
}

void fans() {
    MeasureFoot f = foot("Ventilateur pi\xC3\xA8" "ce lanc\xC3\xA9 \xC3\xA0 fond, sans filament ni chauffe (environ 8 s). R\xC3\xA8gle l'avance du ventilateur.", fan_lines);
    f.buttons[0] = action_button(false, N_("Start"), &img::print_16x16);
    show("calib-ventilateur", fan("--", "0.4 s", "", f, 0));
    f = busy("Mesure du ventilateur... 45%", fan_lines, 45);
    f.buttons[0] = action_button(true, N_("Start"), &img::print_16x16);
    show("calib-ventilateur-mesure", fan("--", "0.4 s", "", f, 0.45f));
    f = foot("Avance du ventilateur r\xC3\xA9gl\xC3\xA9" "e d'apr\xC3\xA8s le temps de mont\xC3\xA9" "e (avant : 0.4 s).", fan_lines, Tone::ok);
    f.buttons[0] = action_button(false, N_("Start"), &img::print_16x16);
    show("calib-ventilateur-fini", fan("0.42 s", "0.7 s", "6850 RPM", f, 1));
    f = foot("Aucune vitesse lue : avance du ventilateur inchang\xC3\xA9" "e.", fan_lines, Tone::danger);
    f.buttons[0] = action_button(false, N_("Start"), &img::print_16x16);
    show("calib-ventilateur-echec", fan("--", "0.4 s", "", f, 0));
}

// ---- Amortissement ----

using DampingPage = Page<DampingModel, draw_damping>;

DampingPage damping(bool measured, MeasureFoot f) {
    DampingPage p { .m = { .chrome = chrome_of("Amortissement"), .range = ui::raw("5-150 Hz"), .foot = f } };
    p.m.axes = { {
        { .label = ui::raw("Axe X \xC2\xB7 48.0 Hz"), .value = ui::raw(measured ? "zeta 0.082" : "zeta --"), .sub = ui::raw(measured ? "Q 6.1  -3 dB 3.2 Hz" : ""), .big = true },
        { .label = ui::raw("Axe Y \xC2\xB7 41.0 Hz"), .value = ui::raw(measured ? "zeta 0.095" : "zeta --"), .sub = ui::raw(measured ? "Q 5.3  -3 dB 2.9 Hz" : ""), .big = true },
    } };
    p.m.measured = { measured, measured };
    if (measured) {
        p.curves.push_back({ damping_curves(), &style::accent, 0.35f, 0.08f, 0.8f });
        p.curves.push_back({ damping_curves(), &style::curve_blue, 0.28f, 0.07f, 0.7f });
    }
    return p;
}

void dampings() {
    MeasureFoot f = foot("D\xC3\xA9marrer prend d'abord l'origine : acc\xC3\xA9l\xC3\xA9rom\xC3\xA8tre pas encore sur la buse (retirez-le s'il y est).", damping_lines);
    f.buttons = { action_button(false, N_("Start"), &img::print_16x16), { .label = ui::tr(N_("Apply")), .icon = &img::ok_16x16 },
        { .label = ui::tr(N_("Prusa value")), .icon = &img::arrow_left_16x16, .look = ui::Look::outline } };
    f.enabled = 0b001;
    show("calib-amortissement", damping(false, f));
    MeasureFoot b = busy("Mesure de l'axe X... 45%", damping_lines, 45);
    b.buttons = f.buttons;
    b.buttons[0] = action_button(true, N_("Start"), &img::print_16x16);
    b.enabled = 0b001;
    show("calib-amortissement-mesure", damping(true, b));
    MeasureFoot d = foot("Amortissement de l'input shaper : X 0.082, Y 0.095 (Prusa 0.100).", damping_lines, Tone::ok);
    d.buttons = f.buttons;
    d.enabled = 0b111;
    show("calib-amortissement-fini", damping(true, d));
    MeasureFoot e = foot("L'acc\xC3\xA9l\xC3\xA9rom\xC3\xA8tre ne r\xC3\xA9pond pas.", damping_lines, Tone::danger);
    e.buttons = f.buttons;
    e.enabled = 0b101;
    show("calib-amortissement-echec", damping(false, e));
}

/// Input shaper (18/12) : la même page, en mesure puis au bilan
void shapers() {
    DampingPage p = damping(true, busy("Mesure de l'axe Y... 40%", damping_lines, 40));
    p.m.chrome = chrome_of("Input Shaper");
    p.m.range = ui::raw("30-99 Hz");
    p.m.axes = { {
        { .label = ui::raw("Axe X"), .value = ui::raw("MZV 62.2 Hz"), .sub = ui::raw(""), .big = true },
        { .label = ui::raw("Axe Y"), .value = ui::raw("MZV 46.8 Hz"), .sub = ui::raw(""), .big = true },
    } };
    p.m.foot.buttons[2] = { .label = ui::tr(N_("Close")), .look = ui::Look::outline };
    show("calib-input-shaper-mesure", p);
    const auto buttons = p.m.foot.buttons;
    p.m.foot = foot("Vibrations restantes contre avant (estim\xC3\xA9) : X -77 %, Y -84 %", damping_lines, Tone::ok);
    p.m.foot.buttons = buttons;
    p.m.axes[0].value = ui::raw("MZV 59.6 Hz");
    p.m.axes[0].sub = ui::raw("avant MZV 62.2 Hz");
    p.m.axes[1].value = ui::raw("MZV 47.0 Hz");
    p.m.axes[1].sub = ui::raw("avant MZV 46.8 Hz");
    show("calib-input-shaper-fini", p);
}

// ---- Dilatation de la buse ----

using ExpansionPage = Page<ExpansionModel, draw_expansion>;

ExpansionPage expansion(const char *title, const char *slope, Tone tone, const char *spread, MeasureFoot f) {
    ExpansionPage p { .m = { .chrome = chrome_of(N_("Nozzle expansion")), .foot = f } };
    p.m.slope = { .label = ui::raw(title), .value = ui::raw(slope), .sub = ui::raw("Prusa 0.120 um/\xC2\xB0" "C"), .tone = tone, .big = true };
    p.m.at_250 = ui::raw("\xC3\x80 250\xC2\xB0" "C : +2.1 um");
    p.m.spread = ui::raw(spread);
    p.curves.push_back({ expansion_chart(), &style::text_strong, 0.5f, 2.f, 0.5f });
    return p;
}

void expansions() {
    MeasureFoot f = foot("Buse vide, plateau d\xC3\xA9gag\xC3\xA9. Centre palp\xC3\xA9 de 170 \xC3\xA0 260\xC2\xB0" "C et retour, nettoy\xC3\xA9 \xC3\xA0 la mont\xC3\xA9" "e, ~10 min.", expansion_lines);
    f.buttons = { action_button(false, N_("Start"), &img::print_16x16), { .label = ui::tr(N_("Prusa value")), .icon = &img::arrow_left_16x16, .look = ui::Look::outline } };
    f.enabled = 0b001;
    show("calib-dilatation", expansion("Valeur Prusa", "0.120 um/\xC2\xB0" "C", Tone::neutral, "", f));
    MeasureFoot b = busy("Plateau \xC3\xA0 60\xC2\xB0" "C stable, origine, nettoyage de la buse... 12%", expansion_lines, 12);
    b.buttons = f.buttons;
    b.buttons[0] = action_button(true, N_("Start"), &img::print_16x16);
    b.enabled = 0b001;
    show("calib-dilatation-mesure", expansion("Mesur\xC3\xA9" "e", "0.131 um/\xC2\xB0" "C", Tone::neutral, "", b));
    MeasureFoot d = foot("Gard\xC3\xA9" "e pour cette buse : Z la suit d\xC3\xA9sormais. Le maillage gard\xC3\xA9 est effac\xC3\xA9.", expansion_lines, Tone::ok);
    d.buttons = f.buttons;
    d.enabled = 0b011;
    show("calib-dilatation-fini", expansion("Mesur\xC3\xA9" "e", "0.131 um/\xC2\xB0" "C", Tone::neutral, "Hyst\xC3\xA9r\xC3\xA9sis 1.2 um", d));
    MeasureFoot e = foot("Refus\xC3\xA9" "e : palpages trop dispers\xC3\xA9s. Nettoyez la pointe de la buse et le plateau.", expansion_lines, Tone::warning);
    e.buttons = f.buttons;
    e.enabled = 0b001;
    show("calib-dilatation-echec", expansion("Mesur\xC3\xA9" "e", "0.188 um/\xC2\xB0" "C", Tone::warning, "Dispersion 9.4 um", e));
}

// ---- Accélération du filament ----

EJumpModel e_jump(bool has, uint8_t done, MeasureFoot f) {
    EJumpModel m { .chrome = chrome_of("Empl. 2 \xC2\xB7 Acc\xC3\xA9l."), .range = ui::raw("5-40 mm/s"), .bar_count = 8, .foot = f };
    m.values = { {
        { .label = ui::tr(N_("Safe jump")), .value = ui::raw(has ? "12.5 mm/s" : "--") },
        { .label = ui::tr(N_("Max filament accel.")), .value = ui::raw("1250 mm/s2") },
        { .label = ui::tr(N_("Line accel. (est.)")), .value = ui::raw("6800 mm/s2"), .tone = has ? Tone::accent : Tone::neutral },
    } };
    const Tone tones[] = { Tone::ok, Tone::ok, Tone::ok, Tone::ok, Tone::warning, Tone::danger, Tone::danger, Tone::danger };
    for (uint8_t i = 0; i < m.bar_count; ++i) {
        m.bars[i] = { uint8_t(12 * (i + 1)), i < done ? tones[i] : Tone::neutral };
    }
    m.saved = has ? 40 : -1;
    return m;
}

void e_jumps() {
    MeasureFoot f = foot("Plus rapide, pas plus beau. Pour une belle pi\xC3\xA8""ce, gardez la valeur de Prusa. Mesure : sauts \xC3\xA0 la purge, ~60 mm, 1 min.", e_jump_lines);
    f.buttons = { action_button(false, N_("Start"), &img::print_16x16), { .label = ui::tr(N_("Prusa value")), .icon = &img::arrow_left_16x16, .look = ui::Look::outline } };
    f.enabled = 0b001;
    show<EJumpModel, draw_e_jump>("calib-acceleration-filament", e_jump(false, 0, f));
    MeasureFoot b = busy("Saut de l'extrudeur 15.0 mm/s (3/8)", e_jump_lines, 37);
    b.buttons = f.buttons;
    b.buttons[0] = action_button(true, N_("Start"), &img::print_16x16);
    b.enabled = 0b001;
    show<EJumpModel, draw_e_jump>("calib-acceleration-filament-mesure", e_jump(false, 3, b));
    MeasureFoot d = foot("Saut s\xC3\xBBr gard\xC3\xA9 : 12.5 mm/s. Retirez le filament purg\xC3\xA9.", e_jump_lines, Tone::ok);
    d.buttons = f.buttons;
    d.enabled = 0b011;
    show<EJumpModel, draw_e_jump>("calib-acceleration-filament-fini", e_jump(true, 8, d));
    MeasureFoot e = foot("Cal\xC3\xA9 d\xC3\xA8s le premier palier : rien de gard\xC3\xA9. V\xC3\xA9rifiez l'extrudeur.", e_jump_lines, Tone::danger);
    e.buttons = f.buttons;
    e.enabled = 0b001;
    show<EJumpModel, draw_e_jump>("calib-acceleration-filament-echec", e_jump(false, 1, e));
}

// ---- Vitesses critiques ----

SpeedModel speed(uint8_t done, bool critical, MeasureFoot f) {
    SpeedModel m { .chrome = chrome_of("Vitesses critiques"), .bar_count = 13, .foot = f };
    for (uint8_t a = 0; a < 2; ++a) {
        SpeedModel::Axis &axis = m.axes[a];
        axis.title = ui::tr(a ? N_("Y axis") : N_("X axis"));
        if (done == 13) {
            axis.note = ui::raw(critical && a == 0 ? "\xC3\x80 \xC3\xA9viter : 35, 40 mm/s" : "Aucune vitesse critique");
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
    MeasureFoot f = foot("Fixez l'acc\xC3\xA9l\xC3\xA9rom\xC3\xA8tre sur l'extrudeur, puis D\xC3\xA9marrer (X et Y, environ 1 min).", speed_lines);
    f.buttons[0] = action_button(false, N_("Start"), &img::print_16x16);
    show<SpeedModel, draw_speed>("calib-vitesses", speed(0, false, f));
    MeasureFoot b = busy("Mesure de l'axe X... 54%", speed_lines, 54);
    b.buttons[0] = action_button(true, N_("Start"), &img::print_16x16);
    show<SpeedModel, draw_speed>("calib-vitesses-mesure", speed(7, false, b));
    MeasureFoot d = foot("Barres orange : vitesses \xC3\xA0 \xC3\xA9viter. Au-dessus de 50 mm/s, des vibrations \xC3\xA9" "chappent \xC3\xA0 l'acc\xC3\xA9l\xC3\xA9rom\xC3\xA8tre.", speed_lines, Tone::ok);
    d.buttons[0] = action_button(false, N_("Start"), &img::print_16x16);
    show<SpeedModel, draw_speed>("calib-vitesses-fini", speed(13, true, d));
    MeasureFoot e = foot("Laissez la buse refroidir sous 50\xC2\xB0" "C, puis relancez.", speed_lines, Tone::warning);
    e.buttons[0] = action_button(false, N_("Start"), &img::print_16x16);
    show<SpeedModel, draw_speed>("calib-vitesses-echec", speed(0, false, e));
}

// ---- MPC ----

MpcModel mpc(int8_t current, bool failed, MeasureFoot f) {
    using Mark = ui::StepSpec::Mark;
    MpcModel m { .chrome = chrome_of("Calibration MPC"), .temp = ui::raw("143 \xC2\xB0" "C"), .foot = f };
    const char *texts[] = { N_("Cooling"), N_("Free heating"), N_("Measuring losses (fan)"), N_("Computing the model") };
    for (int8_t i = 0; i < 4; ++i) {
        m.steps[i] = { ui::tr(texts[i]), i < current ? Mark::done : i == current ? (failed ? Mark::failed : Mark::current) : Mark::todo };
    }
    return m;
}

void mpcs() {
    MeasureFoot f = foot("Gardez le plateau d\xC3\xA9gag\xC3\xA9 ; le ventilateur tourne par moments", mpc_lines);
    f.buttons[0] = action_button(false, N_("Calibrate"), &img::calibrate_white_16x16);
    show<MpcModel, draw_mpc>("calib-mpc", mpc(-1, false, f));
    MeasureFoot b = busy("En cours : 45 %", mpc_lines, 45);
    b.buttons[0] = action_button(true, N_("Calibrate"), &img::calibrate_white_16x16);
    show<MpcModel, draw_mpc>("calib-mpc-mesure", mpc(1, false, b));
    MeasureFoot d = foot("Mod\xC3\xA8le gard\xC3\xA9 : le MPC peut \xC3\xAAtre choisi", mpc_lines, Tone::ok);
    d.buttons[0] = f.buttons[0];
    show<MpcModel, draw_mpc>("calib-mpc-fini", mpc(4, false, d));
    MeasureFoot e = foot("La temp\xC3\xA9rature ne se stabilise pas", mpc_lines, Tone::danger);
    e.buttons[0] = f.buttons[0];
    show<MpcModel, draw_mpc>("calib-mpc-echec", mpc(2, true, e));
}

// ---- Essai de collision ----

HitModel hit(const char *force, const char *hits, const char *time, MeasureFoot f) {
    HitModel m { .chrome = chrome_of("Essai de choc"), .foot = f };
    m.info = ui::raw(keep("Plateau descendu, buse froide : donnez 3 coups secs vers le haut sous la buse, \xC3\xA0 1 s d'\xC3\xA9" "cart, avec un b\xC3\xA2ton en bois.", hit_info_lines));
    m.values = { {
        { .label = ui::tr(N_("Force")), .value = ui::raw(force), .sub = ui::raw("Seuil 400 g"), .big = true },
        { .label = ui::tr(N_("Hits")), .value = ui::raw(hits), .big = true },
        { .label = ui::tr(N_("Time left")), .value = ui::raw(time), .big = true },
    } };
    return m;
}

void hits() {
    MeasureFoot f = foot("Tapez sous la buse maintenant.", hit_lines);
    f.buttons[0] = { .label = ui::tr(N_("Retry")), .look = ui::Look::primary };
    f.enabled = 0;
    show<HitModel, draw_hit>("calib-collision-mesure", hit("120 g", "1/3", "42 s", f));
    MeasureFoot d = foot("3 chocs vus : la s\xC3\xA9" "curit\xC3\xA9 collision fonctionne.", hit_lines, Tone::ok);
    d.buttons[0] = f.buttons[0];
    show<HitModel, draw_hit>("calib-collision-fini", hit("--", "3/3", "--", d));
    MeasureFoot e = foot("Aucun choc assez fort : le plus fort 310 g, il faut 400 g. Tapez plus fort.", hit_lines, Tone::warning);
    e.buttons[0] = f.buttons[0];
    show<HitModel, draw_hit>("calib-collision-echec", hit("--", "0/3", "--", e));
}

// ---- PA ----

using PaPage = Page<PaModel, draw_pa>;

PaPage pa(const char *k, const char *sub, const char *alert, bool curve, MeasureFoot f) {
    PaPage p { .m = { .chrome = chrome_of("Emplacement 2 \xC2\xB7 PA", 2), .foot = f } };
    p.m.value = { .label = ui::tr(N_("Pressure advance")), .value = ui::raw(k), .sub = ui::raw(sub), .big = true };
    p.m.spool = ui::raw("PLA Prusament");
    p.m.alert = ui::tr(alert); // un msgid, ou le texte français d'exemple
    p.m.curve = curve;
    p.m.k = { ui::raw("K 0.0200"), ui::raw("0.0350"), ui::raw("0.0500") };
    p.m.waves = 0b111;
    p.m.toggles = { {
        { .label = ui::raw("PA imprimante"), .accessory = ui::Accessory::toggle_on },
        { .label = ui::raw("Compact") },
        { .label = ui::tr(N_("Best line")) },
    } };
    p.m.toggles_enabled = curve ? 0b111 : 0b011;
    if (curve) {
        p.curves.push_back({ pa_curve(), &style::curve_blue, 0.3f, 0.1f, 0.5f });
        p.curves.push_back({ pa_curve(), &style::accent, 0.3f, 0.12f, 0.6f });
        p.curves.push_back({ pa_curve(), &style::danger, 0.3f, 0.15f, 0.75f });
    }
    return p;
}

void pas() {
    MeasureFoot f = foot("Imprime une ligne d'essai par K \xC3\xA0 l'avant du plateau.", pa_lines);
    f.buttons = { action_button(false, N_("Measure"), &img::nozzle_16x16), { .label = ui::tr(N_("Clear")), .look = ui::Look::danger },
        { .label = ui::tr(N_("Min. temp.")) } };
    f.enabled = 0b101;
    show("calib-pa", pa("--", "Non mesur\xC3\xA9", "PA \xC3\xA0 mesurer", false, f));
    MeasureFoot b = busy("Ligne 3/8 : K = 0.0300", pa_lines, 37);
    b.buttons = f.buttons;
    b.buttons[0] = action_button(true, N_("Measure"), &img::nozzle_16x16);
    b.enabled = 0b101;
    show("calib-pa-mesure", pa("--", "Non mesur\xC3\xA9", "PA \xC3\xA0 mesurer", false, b));
    MeasureFoot d = foot("Mesur\xC3\xA9 : K = 0.0350. Courbes sur la cl\xC3\xA9 USB.", pa_lines, Tone::ok);
    d.buttons = f.buttons;
    d.enabled = 0b111;
    show("calib-pa-fini", pa("0.0350", "Confiance 87/100", "", true, d));
    MeasureFoot e = foot("Peu s\xC3\xBBr (K = 0.0610) : choisissez la meilleure ligne.", pa_lines, Tone::warning);
    e.buttons = f.buttons;
    e.enabled = 0b111;
    show("calib-pa-echec", pa("0.0610", "Confiance 31/100", N_("Slicer PA used"), true, e));

    PaLinesModel l { .chrome = chrome_of("Empl. 2 \xC2\xB7 Ligne", 2), .count = 15, .saved = 6 };
    l.help = ui::raw(keep("La ligne 1 est \xC3\xA0 l'avant ; comptez les traits \xC3\xA0 droite de chaque ligne (trait long = 5). Choisissez la ligne la plus r\xC3\xA9guli\xC3\xA8re.", pa_help_lines));
    static std::array<std::array<char, 20>, 15> texts;
    for (uint8_t i = 0; i < l.count; ++i) {
        snprintf(texts[i].data(), texts[i].size(), "%u: K %.3f", unsigned(i + 1), 0.005 * (i + 1));
        l.lines[i] = ui::raw(texts[i].data());
    }
    l.chrome.focus = tag_body + 6;
    show<PaLinesModel, draw_pa_lines>("calib-pa-lignes", l);
}

// ---- Assistant ----

using Mark = AssistantModel::Mark;

/// Un texte du code mis en forme comme l'écran, dans la langue du banc
template <class... Args>
std::string say(const char *msgid, Args... args) {
    char format[240], out[240];
    ui::translate(msgid).copyToRAM(format, sizeof(format));
    std::snprintf(out, sizeof(out), format, args...);
    return out;
}

/// Les tests de l'écran, dans son ordre ; quick : la calibration rapide (les cinq essentielles). marks : une lettre par test
/// (- sans objet, o à faire, O coché, r en cours, k fait, K fait et coché, x échoué, s sauté, m à la main) ; result : la 2e ligne
/// dit où il en est
AssistantModel assistant(bool quick, const char *marks, std::string info, bool series = false, bool result = false, uint8_t page = 0) {
    struct T {
        const char *name, *sub;
        bool essential;
    };
    static constexpr T tests[] = {
        { N_("Accelerometer"), N_("Flat and firm"), true }, { N_("Motor vibration"), "Phase stepping", true }, { N_("Ringing on prints"), "Input shaper", true },
        { N_("Axis damping"), N_("How fast it stops"), false }, { N_("Critical speeds"), N_("Those that vibrate"), false }, { N_("Max acceleration"), N_("Useful in X and Y"), false },
        { N_("Filter check"), N_("After input shaper"), false }, { N_("Nozzle heating"), N_("MPC model"), true }, { N_("MMU tube length"), N_("Front PTFE"), true },
        { N_("Nozzle expansion"), N_("Exact height when hot"), false }, { N_("Sharp corners"), N_("PA, per spool"), false }, { N_("Min temperature"), N_("Per spool"), false },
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
        const char *const state = k == 'o' ? N_("Coming next") : k == 'r' ? N_("In progress") : k == 'k' ? N_("Passed") : k == 'x' ? N_("Failed: see why") : k == 's' ? N_("Skipped") : t.sub;
        all.push_back({ ui::tr(t.name), ui::tr(k == '-' ? N_("Not needed here") : result ? state : t.sub), mark, k == 'O' || k == 'K' });
    }
    m.rows = assistant_rows(all.size());
    m.info_lines = assistant_info_lines(m.rows, series);
    m.info = ui::raw(keep(info, m.info_lines, style::page.Width() / style::char_w(style::font_body)));
    m.page = page;
    m.pages = assistant_pages(all.size());
    const size_t first = page * assistant_per_page(all.size());
    m.tile_count = uint8_t(std::min<size_t>(all.size() - first, assistant_per_page(all.size())));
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
    m.title_lines = uint8_t(text::wrap(text.data(), assistant_title_chars, assistant_title_lines));
    m.title = ui::raw(text.data());
    m.info = ui::raw(body + 1);
    m.chrome.focus = tag_foot;
    return m;
}

template <class... Args>
AssistantModel guide(style::Tone tone, const char *msgid, Args... args) {
    return guide_text(tone, say(msgid, args...));
}

void foot(AssistantModel &m, const char *a, const char *b, const char *c) {
    const char *const labels[] = { a, b, c };
    constexpr ui::Look looks[] = { ui::Look::primary, ui::Look::raised, ui::Look::outline };
    for (uint8_t i = 0; i < 3; ++i) {
        m.foot.buttons[i] = labels[i] ? ui::ButtonSpec { .label = ui::tr(labels[i]), .look = looks[i] } : ui::ButtonSpec {};
    }
}

void assistants() {
    const auto draw = show<AssistantModel, draw_assistant>;
    const std::string dot = " \xC2\xB7 ";
    // Calibration rapide
    AssistantModel m = assistant(true, "OkOOO", say(N_("Tests to do: %d, about %d min"), 4, 22) + "\n" + say(N_("You will clip the accelerometer on, then remove it.")));
    foot(m, N_("Start"), nullptr, N_("Close"));
    m.chrome.focus = tag_foot;
    draw("calib-assistant", m);
    m.chrome.focus = tag_body + 1; // sous le doigt : comme sous la molette
    draw("calib-assistant-doigt", m);
    m = assistant(true, "kkkkk", say(N_("Everything is done. Touch a test to redo it.")));
    foot(m, N_("Start"), nullptr, N_("Close"));
    m.foot.enabled = 0b110;
    draw("calib-assistant-tout-fait", m);
    m = assistant(true, "kkroo", say(N_("Test %d of %d"), 3, 5) + dot + "54 %" + dot + say(N_("~%d min left"), 18) + "\n" + say(N_("Axis %c: sweep around the resonance"), 'X') + "\n" + say(N_("Stay close: the accelerometer comes off after this.")), true, true);
    foot(m, nullptr, N_("Skip this test"), N_("Stop everything"));
    m.chrome.focus = tag_foot + 2;
    draw("calib-assistant-serie", m);
    m = assistant(true, "kkkxs", say(N_("Finished.")) + " " + say(N_("Passed: %d"), 3) + dot + say(N_("Failed: %d"), 1) + dot + say(N_("Skipped: %d"), 1) + "\n" + say(N_("Touch a test to see its numbers.")), false, true);
    foot(m, N_("Redo the failed ones"), N_("See the summary"), N_("Close"));
    m.chrome.focus = tag_foot + 2;
    draw("calib-assistant-bilan", m);
    // Toutes les calibrations, par série
    for (uint8_t page = 0; page < 3; ++page) {
        m = assistant(false, "kkkOOkOkkOOKmkm-", say(N_("Cold: %d, ~%d min \xC2\xB7 Hot: %d, ~%d min"), 3, 7, 3, 40), false, false, page);
        foot(m, N_("Run cold tests"), N_("Run hot tests"), N_("Close"));
        m.chrome.focus = page ? tag_body + assistant_turn : tag_foot;
        const std::string name = "calib-assistant-page-" + std::to_string(page + 1);
        draw(name.c_str(), m);
    }
    m = assistant(false, "kkkrook--------m", say(N_("Test %d of %d"), 4, 7) + dot + "54 %" + dot + say(N_("~%d min left"), 8) + "\n" + say(N_("Axis %c: short moves with its filter"), 'X'), true, true);
    foot(m, nullptr, N_("Skip this test"), N_("Stop everything"));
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
    m = guide(Tone::warning, N_("The accelerometer does not answer\n1. Check that it is clipped on the nozzle.\n2. Check that its cable is plugged in."));
    foot(m, N_("It's attached"), N_("Skip its tests"), N_("Cancel"));
    draw("calib-assistant-consigne-4-muet", m);
    m = guide_text(Tone::neutral, say(N_("Remove the accelerometer")) + "\n1. " + say(N_("Take it off the nozzle.")) + "\n2. " + say(N_("Put the silicone sock back on the nozzle.")) + "\n3. " + say(N_("Empty and clean the bed.")) + "\n" + say(N_("The nozzle heats only after that.")));
    foot(m, N_("It's done"), nullptr, nullptr);
    draw("calib-assistant-consigne-7-retirer", m);
    m = guide(Tone::warning, N_("The bed is full\nCareful: the nozzle and the bed are hot.\n1. Remove the test prints.\n2. Put the clean sheet back."));
    foot(m, N_("It's done"), nullptr, N_("Stop everything"));
    draw("calib-assistant-consigne-6-plein", m);
    m = guide(Tone::neutral, N_("Empty the bed\n1. Remove everything from it.\n2. Check that it is clean.\nEach test prints in its own place on it."));
    foot(m, N_("It's done"), nullptr, N_("Cancel"));
    draw("calib-assistant-consigne-5-plateau", m);
}

} // namespace

TEST_CASE("od3d calibrations: assistant pages") {
    CHECK(assistant_pages(0) == 1);
    CHECK(assistant_pages(8) == 1); // une page pleine : toutes ses cases sont des tests
    CHECK(assistant_per_page(8) == 8);
    CHECK(assistant_pages(9) == 2);
    CHECK(assistant_per_page(9) == 7); // la dernière case tourne la page
    CHECK(assistant_pages(16) == 3);
    CHECK(assistant_rows(6) == 3);
    CHECK(assistant_rows(7) == 4);
    // Au doigt : 5 mm au moins, et la dernière case au-dessus du pied
    CHECK(assistant_tile(0).Height() >= 36);
    CHECK(assistant_tile(assistant_turn, assistant_info_lines(4, true), 4).Bottom() < foot_button(0).Top());
    CHECK(assistant_tile(5, assistant_info_lines(3, true), 3).Bottom() < foot_button(0).Top());
    CHECK(assistant_two_lines(assistant_tile(0, assistant_info_lines(4, false), 4)));
    CHECK(assistant_two_lines(assistant_tile(0, assistant_info_lines(3, true), 3)));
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
