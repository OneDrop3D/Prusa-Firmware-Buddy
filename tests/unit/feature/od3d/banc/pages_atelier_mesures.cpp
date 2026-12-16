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
    set(m.gain, running ? "Non mesur\xC3\xA9" "e : vitesse de Prusa" : "Chaque changement -2.4 s (mesur\xC3\xA9)");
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
        set_wrapped(m.note, "Cycle 4/6 \xC3\xA0 110 mm/s. Arr\xC3\xAAt : apr\xC3\xA8s ce cycle.", measure::note_columns);
    } else {
        set(m.time[5], "31.9");
        m.cycle[5] = MmuSpeedModel::Cycle::failed;
        set(m.time[6], "28.8");
        m.cycle[6] = MmuSpeedModel::Cycle::passed;
        set_wrapped(m.note, "Bobine pr\xC3\xA9" "charg\xC3\xA9" "e, puis D\xC3\xA9marrer : jusqu'\xC3\xA0 7 cycles de 95 \xC3\xA0 120 mm/s, le palier avant le dernier sans erreur est gard\xC3\xA9 (~4 min).", measure::note_columns);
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
    m.enabled = { view == V::during, true, view != V::during };
    m.chrome.focus = view == V::during ? MmuRubModel::tag_rub : MmuRubModel::tag_cycles;
    switch (view) {
    case V::before:
        set(m.note, "Appuyez sur D\xC3\xA9marrer, puis choisissez la bobine.");
        break;
    case V::during:
        set(m.cycle, "Cycle 7 / 25");
        m.phase = ui::tr(N_("Arriving at the extruder"));
        set(m.heard, "Frottement not\xC3\xA9 : 3");
        set(m.note, "Arr\xC3\xAAt : \xC3\xA0 la fin du cycle.");
        break;
    case V::after:
        set(m.slot, "Bobine 2");
        m.phases[0] = { .name = ui::tr(N_("Into the selector")) };
        set(m.phases[0].range, "2.1 - 2.4 s");
        m.phases[1] = { .name = ui::tr(N_("Arriving at the extruder")), .irregular = !interrupted };
        set(m.phases[1].range, interrupted ? "1.1 - 1.3 s" : "1.1 - 2.6 s");
        m.phases[2] = { .name = ui::tr(N_("Back to the MMU")) };
        set(m.phases[2].range, "5.0 - 5.3 s");
        if (interrupted) {
            m.verdict = ui::tr(N_("The filament did not come back to the MMU."));
            m.tone = style::Tone::warning;
            set(m.counts, "Cycles 8/25, erreurs 0, r\xC3\xA9" "essais 0");
            set(m.rubs, "Frottement entendu : 0");
            set(m.note, "Apr\xC3\xA8s le cycle 8, le filament n'est pas revenu au MMU. D\xC3\xA9" "chargez-le.");
        } else {
            m.verdict = ui::tr(N_("The filament slips on the way in."));
            m.tone = style::Tone::warning;
            set(m.counts, "Cycles 25/25, erreurs 0, r\xC3\xA9" "essais 1");
            set(m.rubs, "Frottement entendu : 4\nSurtout : Avance dans le tube");
            set(m.note, "Conseil : remettez 95 mm/s (Prusa) dans Vitesse de la poulie.");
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
    SpoolCalibModel m { .chrome = chrome_of(ui::raw("Emplacement 2 \xC2\xB7 D\xC3\xA9" "bit, temp.")) };
    set(m.flow, curve ? "18.5 mm3/s" : "-");
    m.has_flow = curve;
    set(m.temperature, curve ? "<=180\xC2\xB0" : "-");
    m.has_temperature = curve;
    set(m.line, curve ? "Limite : 18.5 mm3/s" : "PLA blanc");
    m.limit = curve;
    m.limit_on = curve;
    if (curve) {
        m.curve_title = ui::tr(N_("Force/flow"));
        set(m.range, "2-30 mm3/s");
    }
    set_wrapped(m.note, curve ? "D\xC3\xA9" "bit max mesur\xC3\xA9 : 18.5 mm3/s" : "Chargez cette bobine dans la buse pour la mesurer.", measure::note_columns);
    m.enabled = { true, true, curve, curve, curve };
    m.chrome.focus = curve ? SpoolCalibModel::tag_flow : SpoolCalibModel::tag_limit;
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
    return px == knee || px == knee + 1 ? style::accent : style::thumb_back;
}

void calib_page(ui::Canvas &c, const SpoolCalibModel &m) {
    whole(c, m, draw_spool_calib);
    if (!m.curve_title.empty()) {
        c.pixels(spool_calib_page::curve, example_curve, nullptr);
    }
}

// ---- MMU par l'USB ----

MmuUsbModel example_usb(bool front, bool writing) {
    MmuUsbModel m { .chrome = chrome_of(ui::raw(front ? "MMU par l'USB avant" : "Mise \xC3\xA0 jour USB du MMU"), 3) };
    set_wrapped(m.info,
        front ? "Retirez la cl\xC3\xA9 USB, puis branchez le micro-USB de la carte du MMU sur le port USB avant de l'imprimante. L'imprimante \xC3\xA9" "crit le firmware du MMU qu'elle contient, puis le relit."
              : "Le MMU reste aliment\xC3\xA9 et l'imprimante ne lui parle plus. Reliez le micro-USB du MMU \xC3\xA0 l'ordinateur et lancez l'installation dans PrintForge ou PrusaSlicer.",
        measure::page_columns);
    if (writing) {
        set_wrapped(m.state, "\xC3\x89" "criture et relecture : 42 %", measure::note_columns);
        m.bar = true;
        m.percent = 42;
    } else {
        set_wrapped(m.state, front ? "Le chargeur du MMU ne r\xC3\xA9pond pas. D\xC3\xA9" "branchez et rebranchez son micro-USB, appuyez sur son bouton reset, puis R\xC3\xA9" "essayer."
                                   : "Le MMU attend l'ordinateur.",
            measure::note_columns);
    }
    m.install = front;
    m.retry = front && !writing;
    m.waiting = true;
    m.enabled = { front && !writing, !writing };
    m.chrome.focus = front && !writing ? MmuUsbModel::tag_install : MmuUsbModel::tag_action;
    return m;
}

void speed_page(ui::Canvas &c, const MmuSpeedModel &m) {
    whole(c, m, draw_mmu_speed);
}

void usb_page(ui::Canvas &c, const MmuUsbModel &m) {
    whole(c, m, draw_mmu_usb);
}

} // namespace

TEST_CASE("od3d banc: workshop measures (T106)") {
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
