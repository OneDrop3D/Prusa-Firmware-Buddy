/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.10, fiche T106) : les écrans de mesure de l'Atelier dans le banc
/// d'images, avec les vraies fonctions de dessin : vitesse de la poulie (page_mmu_speed_od3d), débit et température
/// d'une bobine (page_spool_calib_od3d, la courbe est une fenêtre directe sur l'imprimante : ici un tracé d'exemple),
/// mise à jour du MMU par l'USB (page_mmu_usb_od3d), test de frottement du MMU (page_mmu_rub_od3d, T188). L'en-tête et
/// les onglets : ui::header et ui::tab_bar.
#include "banc.hpp"

#include <gui/od3d/page_mmu_rub_od3d.hpp>
#include <gui/od3d/page_mmu_speed_od3d.hpp>
#include <gui/od3d/page_mmu_usb_od3d.hpp>
#include <gui/od3d/page_panels_od3d.hpp>
#include <gui/od3d/page_spool_calib_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d;

namespace {

template <size_t N>
void set(std::array<char, N> &out, const char *s) {
    size_t i = 0;
    for (; s[i] && i + 1 < N; ++i) {
        out[i] = s[i];
    }
    out[i] = '\0';
}

/// Comme l'écran : le texte coupé en lignes
template <size_t N>
void set_wrapped(std::array<char, N> &out, const char *s, size_t columns) {
    set(out, s);
    text::wrap(out.data(), columns);
}

ui::Chrome chrome_of(ui::Text title, uint8_t tab = 2) {
    ui::Chrome ch { .title = title, .has_back = true, .nozzle = 24, .bed = 21, .chamber = 22, .network = &img::lan_16x16, .tab = tab };
    set(ch.clock, "19:43");
    return ch;
}

template <class Model>
void whole(ui::Canvas &c, const Model &m, void (*draw)(ui::Canvas &, const Model &)) {
    draw(c, m);
    ui::header(c, m.chrome);
    ui::tab_bar(c, m.chrome);
}

// ---- Vitesse de la poulie ----

MmuSpeedModel example_speed(bool running) {
    MmuSpeedModel m { .chrome = chrome_of(ui::tr(N_("Pulley speed"))) };
    set(m.speed, running ? "95 mm/s" : "115 mm/s");
    m.faster = !running;
    set(m.prusa, "Prusa 95 mm/s");
    set(m.gain, running ? "Non mesur\xC3\xA9" "e : vitesse de Prusa" : "Gain mesur\xC3\xA9 : 2.4 s par changement");
    m.cycles = 7;
    const char *levels[] = { "95", "100", "105", "110", "115", "120", running ? "-5" : "115" };
    const char *times[] = { "31.2", "30.4", "29.8", "29.1", "28.7", "--", "--" };
    for (uint8_t i = 0; i < 7; ++i) {
        set(m.level[i], levels[i]);
        set(m.time[i], times[i]);
        m.cycle[i] = i < 5 ? MmuSpeedModel::Cycle::passed : MmuSpeedModel::Cycle::none;
    }
    if (running) {
        set(m.time[3], "...");
        m.cycle[3] = MmuSpeedModel::Cycle::running;
        m.cycle[4] = MmuSpeedModel::Cycle::none;
        set(m.time[4], "--");
        set_wrapped(m.note, "Essai 4 sur 6, \xC3\xA0 110 mm/s. \xC2\xAB Annuler \xC2\xBB arr\xC3\xAAte apr\xC3\xA8s celui-ci.", measure::note_columns);
    } else {
        set(m.time[5], "31.9");
        m.cycle[5] = MmuSpeedModel::Cycle::failed;
        set(m.time[6], "28.8");
        m.cycle[6] = MmuSpeedModel::Cycle::passed;
        set_wrapped(m.note, "Pr\xC3\xA9" "chargez d'abord la bobine. Le MMU acc\xC3\xA9l\xC3\xA8re, puis garde la vitesse la plus rapide sans erreur, moins un cran (~4 min).", measure::note_columns);
    }
    m.busy = running;
    set(m.slot, "Emplacement 2");
    m.enabled = { true, !running, !running };
    m.chrome.focus = MmuSpeedModel::tag_action;
    return m;
}

// ---- Test de frottement (T188) ----

/// interrupted : vue « après » d'un test arrêté parce que le filament n'est pas revenu (relecture C5)
MmuRubModel example_rub(MmuRubModel::View view, bool interrupted = false) {
    using V = MmuRubModel::View;
    MmuRubModel m { .chrome = chrome_of(ui::tr(N_("Rub test"))) };
    m.view = view;
    m.busy = view == V::during;
    set(m.cycles, "25 cycles (~13 min)");
    m.enabled = { view == V::during, true, view != V::during, true };
    m.chrome.focus = view == V::during ? MmuRubModel::tag_rub : MmuRubModel::tag_cycles;
    switch (view) {
    case V::before:
        set(m.note, "Appuyez sur D\xC3\xA9marrer, puis choisissez la bobine.");
        break;
    case V::during:
        set(m.cycle, "Cycle 7/25");
        m.phase = ui::tr(N_("Arriving at the extruder"));
        set(m.heard, "Frottement not\xC3\xA9 : 3");
        set(m.left, "reste ~10 min");
        set(m.note, "\xC2\xAB Annuler \xC2\xBB arr\xC3\xAAte \xC3\xA0 la fin de ce cycle.");
        break;
    case V::after:
        set(m.slot, "Emplacement 2");
        m.phases[0] = { .name = ui::tr(N_("Into the selector")) };
        set(m.phases[0].range, "2.1-2.4 s");
        m.phases[1] = { .name = ui::tr(N_("Arriving at the extruder")), .irregular = !interrupted };
        set(m.phases[1].range, interrupted ? "1.1-1.3 s" : "1.1-2.6 s");
        m.phases[2] = { .name = ui::tr(N_("Back to the MMU")) };
        set(m.phases[2].range, "5.0-5.3 s");
        if (interrupted) {
            m.verdict = ui::tr(N_("Filament did not return to the MMU."));
            m.tone = style::Tone::warning;
            set(m.counts, "Cycles 8/25, erreurs 0, r\xC3\xA9" "essais 0");
            set(m.rubs, "Frottement entendu : 0");
            set(m.note, "Apr\xC3\xA8s le cycle 8, le filament n'est pas revenu au MMU. D\xC3\xA9" "chargez-le.");
        } else {
            m.verdict = ui::tr(N_("The filament slips on the way in."));
            m.tone = style::Tone::warning;
            set(m.counts, "Cycles 25/25, erreurs 0, r\xC3\xA9" "essais 1");
            set(m.rubs, "Frottement entendu : 4\nSurtout : Avance dans le tube");
            set(m.note, "Conseil : remettez 95 mm/s (Prusa) dans Vitesse MMU.");
            m.speed = true;
        }
        m.note_tone = style::Tone::warning;
        break;
    }
    return m;
}

void rub_page(ui::Canvas &c, const MmuRubModel &m) {
    whole(c, m, draw_mmu_rub);
}

// ---- Débit et température ----

SpoolCalibModel example_calib(bool curve) {
    SpoolCalibModel m { .chrome = chrome_of(ui::tr(N_("Min. temperature"))) };
    set(m.temperature, curve ? "180\xC2\xB0 ou moins" : "Pas encore mesur\xC3\xA9");
    m.has_temperature = curve;
    set(m.slot, "Emplacement 2");
    set(m.line, "PLA blanc");
    if (curve) {
        m.curve_title = ui::tr(N_("Force"));
        set(m.range, "de 215 \xC3\xA0 180\xC2\xB0");
    }
    m.foot.note = ui::tr(curve ? N_("Measured and saved. You will be warned if a file prints this spool colder.") : N_("Finds the lowest temperature that still prints this spool well (8 to 12 min)."));
    m.foot.tone = curve ? style::Tone::ok : style::Tone::neutral;
    m.enabled = { true, true, curve };
    m.chrome.focus = curve ? SpoolCalibModel::tag_temp : SpoolCalibModel::tag_csv;
    return m;
}

/// Sur l'imprimante, la courbe est la fenêtre directe SpoolCalibGraph : ici, un tracé d'exemple dans le même rect
Color example_curve(const void *, int x, int y, Color under) {
    const Rect16 r = spool_calib_page::curve;
    const int px = x - r.Left(), py = r.Top() + r.Height() - 1 - y;
    const int knee = r.Width() * 2 / 3;
    const int f = px < knee ? px * r.Height() / (2 * knee) : r.Height() / 2 + (px - knee) * 2; // style: courbe d'exemple
    if (std::abs(py - f) <= 1) {
        return style::text_soft;
    }
    return px == knee || px == knee + 1 ? style::curve_blue : style::thumb_back; // DESIGN-2 : comme SpoolCalibGraph
}

void calib_page(ui::Canvas &c, const SpoolCalibModel &m) {
    whole(c, m, draw_spool_calib);
    if (!m.curve_title.empty()) {
        c.pixels(spool_calib_page::curve, example_curve, nullptr);
    }
}

// ---- MMU par l'USB ----

MmuUsbModel example_usb(bool front, bool writing) {
    MmuUsbModel m { .chrome = chrome_of(ui::tr(front ? N_("MMU via front USB") : N_("MMU USB update")), 3) };
    using Mark = ui::StepSpec::Mark;
    if (front) {
        m.info = ui::tr(N_("The printer holds the MMU firmware: no computer needed. It writes it, then checks it."));
        m.steps = { { { ui::tr(N_("Remove the USB drive from the printer")), Mark::done }, { ui::tr(N_("Plug the MMU micro-USB into the front port")), Mark::done },
            { ui::tr(N_("Tap Install, wait until it is verified")), writing ? Mark::current : Mark::failed }, { ui::tr(N_("Unplug the cable, then tap Finish")) } } };
        m.step_count = 4;
    } else {
        m.info = ui::tr(N_("The MMU stays powered, but the printer no longer talks to it."));
        m.steps = { { { ui::tr(N_("Plug the MMU micro-USB into the computer")) }, { ui::tr(N_("Install with PrintForge or PrusaSlicer")) }, { ui::tr(N_("Come back here and tap Finish")) } } };
        m.step_count = 3;
    }
    if (writing) {
        set_wrapped(m.state, "\xC3\x89" "criture et relecture : 42 %", measure::note_columns);
        m.bar = true;
        m.percent = 42;
    } else {
        set_wrapped(m.state, front ? "Le chargeur du MMU ne r\xC3\xA9pond pas. D\xC3\xA9" "branchez et rebranchez son micro-USB, appuyez sur son bouton reset, puis R\xC3\xA9" "essayer."
                                   : "Le MMU attend l'ordinateur.",
            measure::note_columns);
    }
    m.tone = front && !writing ? style::Tone::danger : style::Tone::neutral;
    m.install = front;
    m.retry = front && !writing;
    m.waiting = true;
    m.enabled = { front && !writing, !writing };
    m.chrome.focus = front && !writing ? MmuUsbModel::tag_install : MmuUsbModel::tag_action;
    return m;
}

// ---- Moteurs du MMU (les textes de screen_mmu_od3d.cpp) ----

/// blocked : la note qui dit pourquoi la poulie et le sélecteur sont gris ; nullptr : au repos, ou nettoyage
PanelsModel example_motors(bool cleaning, const char *blocked = nullptr) {
    PanelsModel m { .chrome = chrome_of(ui::tr(N_("MMU motors"))) };
    static constexpr const char *numbers[] = { "1", "2", "3", "4", "5" };
    const bool on = !cleaning && !blocked;
    m.panel[0] = { .title = on ? ui::tr(N_("Pulley (pushes the filament)")) : ui::tr(N_("Pulley")), .columns = 3, .cells = 3 };
    m.panel[0].note = blocked ? ui::tr(blocked) : ui::raw(cleaning ? "tourne : brossez-la (arr\xC3\xAAt dans 42 s)" : "sur l'emplacement 2");
    m.panel[0].cell[0] = { .label = ui::tr(N_("Back 10 mm")), .enabled = on, .first = 0 };
    m.panel[0].cell[1] = { .label = ui::tr(N_("Forward 10 mm")), .enabled = on, .first = 1 };
    m.panel[0].cell[2] = { .label = cleaning ? ui::tr(N_("Stop cleaning")) : ui::tr(N_("Clean")), .look = cleaning ? ui::Look::danger : ui::Look::raised, .enabled = !blocked, .first = 2 };
    m.panel[1] = { .title = ui::tr(N_("Selector (picks the spool)")), .note = ui::raw("position : 2"), .columns = 6, .cells = 6 };
    m.panel[2] = { .title = ui::tr(N_("Pressure roller (idler)")), .note = on ? ui::raw("sur 2, libre dans 97 s") : ui::tr(N_("free")), .columns = 6, .cells = 6 };
    for (uint8_t i = 0; i < 6; ++i) {
        PanelsModel::Cell &sel = m.panel[1].cell[i], &idl = m.panel[2].cell[i];
        sel = { .label = i < 5 ? ui::raw(numbers[i]) : ui::tr(N_("Park")), .spool = { i == 1 ? std::optional(Color::from_raw(0xEDEDED)) : std::nullopt, 80 }, .has_spool = i < 5, .look = i == 1 ? ui::Look::selected : ui::Look::raised, .enabled = on, .first = i }; // style: teinte de bobine d'exemple
        idl = { .label = i ? ui::raw(numbers[i - 1]) : ui::tr(N_("Free")), .look = i == (on ? 2 : 0) ? ui::Look::selected : ui::Look::raised, .enabled = !cleaning, .first = i };
    }
    m.chrome.focus = cleaning ? panels::tag(0, 2) : blocked ? panels::tag(2, 3) : panels::tag(1, 2);
    return m;
}

void motors_page(ui::Canvas &c, const PanelsModel &m) {
    whole(c, m, draw_panels);
}

void speed_page(ui::Canvas &c, const MmuSpeedModel &m) {
    whole(c, m, draw_mmu_speed);
}

void usb_page(ui::Canvas &c, const MmuUsbModel &m) {
    whole(c, m, draw_mmu_usb);
}

} // namespace

TEST_CASE("od3d banc: workshop measures (T106)") {
    banc::page("mmu-moteurs", motors_page, example_motors(false));
    banc::page("mmu-moteurs-nettoyage", motors_page, example_motors(true));
    banc::page("mmu-moteurs-filament", motors_page, example_motors(false, N_("filament inside: unload it first")));
    banc::page("vitesse-poulie", speed_page, example_speed(false));
    banc::page("vitesse-poulie-mesure", speed_page, example_speed(true));
    banc::page("frottement-avant", rub_page, example_rub(MmuRubModel::View::before));
    banc::page("frottement-pendant", rub_page, example_rub(MmuRubModel::View::during));
    banc::page("frottement-apres", rub_page, example_rub(MmuRubModel::View::after));
    banc::page("frottement-interrompu", rub_page, example_rub(MmuRubModel::View::after, true));
    banc::page("debit-temperature", calib_page, example_calib(true));
    banc::page("debit-temperature-vide", calib_page, example_calib(false));
    banc::page("mmu-usb", usb_page, example_usb(false, false));
    banc::page("mmu-usb-avant", usb_page, example_usb(true, false));
    banc::page("mmu-usb-ecriture", usb_page, example_usb(true, true));
}
