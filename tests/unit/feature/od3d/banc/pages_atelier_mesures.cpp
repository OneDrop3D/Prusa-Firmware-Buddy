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

#include <algorithm>
#include <cstdio>
#include <vector>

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

/// Le vrai texte de l'écran : msgid traduit, puis ses valeurs
template <size_t N, class... Args>
void say(std::array<char, N> &out, const char *msgid, Args... args) {
    char format[256];
    ui::translate(msgid).copyToRAM(format, sizeof(format));
    if constexpr (sizeof...(Args) == 0) {
        set(out, format);
    } else {
        std::snprintf(out.data(), N, format, args...);
    }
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
    say(m.prusa, N_("Prusa %d mm/s"), 95);
    running ? say(m.gain, N_("Not measured: Prusa speed")) : say(m.gain, N_("Measured gain: %.1f s per change"), 2.4);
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
        say(m.note, N_("Test %d of %d, at %d mm/s. Cancel stops after this one."), 4, 6, 110);
    } else {
        set(m.time[5], "31.9");
        m.cycle[5] = MmuSpeedModel::Cycle::failed;
        set(m.time[6], "28.8");
        m.cycle[6] = MmuSpeedModel::Cycle::passed;
        say(m.note, N_("Preload the spool first. The MMU speeds up, then keeps the fastest speed without error, minus one step (~4 min)."));
    }
    m.busy = running;
    say(m.slot, N_("Slot %i"), 2);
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
    say(m.cycles, N_("%d cycles (~%d min)"), 25, 13);
    m.enabled = { view == V::during, true, view != V::during, true };
    m.chrome.focus = view == V::during ? MmuRubModel::tag_rub : MmuRubModel::tag_cycles;
    switch (view) {
    case V::before:
        say(m.note, N_("Press Start, then choose the spool."));
        break;
    case V::during:
        say(m.cycle, N_("Cycle %d/%d"), 7, 25);
        m.phase = ui::tr(N_("Arriving at the extruder"));
        say(m.heard, N_("Rubbing noted: %d"), 3);
        say(m.left, N_("~%d min left"), 10);
        say(m.note, N_("Cancel stops at the end of this cycle."));
        break;
    case V::after:
        say(m.slot, N_("Slot %d"), 2);
        m.phases[0] = { .name = ui::tr(N_("Into the selector")) };
        set(m.phases[0].range, "2.1-2.4 s");
        m.phases[1] = { .name = ui::tr(N_("Arriving at the extruder")), .irregular = !interrupted };
        set(m.phases[1].range, interrupted ? "1.1-1.3 s" : "1.1-2.6 s");
        m.phases[2] = { .name = ui::tr(N_("Back to the MMU")) };
        set(m.phases[2].range, "5.0-5.3 s");
        if (interrupted) {
            m.verdict = ui::tr(N_("Filament did not return to the MMU."));
            m.tone = style::Tone::warning;
            say(m.counts, N_("Cycles %d/%d, errors %d, retries %d"), 8, 25, 0, 0);
            say(m.rubs, N_("Rubbing heard: %d"), 0);
            say(m.note, N_("After cycle %d, the filament did not come back to the MMU. Unload it."), 8);
        } else {
            m.verdict = ui::tr(N_("The filament slips on the way in."));
            m.tone = style::Tone::warning;
            say(m.counts, N_("Cycles %d/%d, errors %d, retries %d"), 25, 25, 0, 1);
            std::array<char, 48> where;
            say(where, N_("Pressure roller or extruder")); // le plus long des lieux
            say(m.rubs, N_("Rubbing heard: %d\nMostly: %s"), 4, where.data());
            say(m.note, N_("Advice: set %d mm/s (Prusa) again in Pulley speed."), 95);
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
    static std::array<char, 48> title;
    say(title, N_("Slot %d \xC2\xB7 Min. temp"), 2);
    SpoolCalibModel m { .chrome = chrome_of(ui::raw(title.data())) };
    curve ? say(m.temperature, N_("%d\xC2\xB0 or less"), 180) : say(m.temperature, N_("Not measured"));
    m.has_temperature = curve;
    set(m.line, "PLA blanc");
    if (curve) {
        m.curve_title = ui::tr(N_("Force"));
        say(m.range, N_("%d to %d\xC2\xB0"), 215, 180);
    }
    static std::array<std::array<char, 192>, 2> notes;
    ui::translate(curve ? N_("Measured and saved. You will be warned if a file prints this spool colder.") : N_("Finds the lowest temperature that still prints this spool well (8 to 12 min).")).copyToRAM(notes[curve].data(), notes[curve].size());
    m.foot.note = ui::raw(notes[curve].data());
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
        std::array<char, 64> label;
        say(label, N_("Writing and reading back:"));
        std::snprintf(m.state.data(), m.state.size(), "%s 42 %%", label.data()); // comme compose() de l'écran
        m.bar = true;
        m.percent = 42;
    } else {
        say(m.state, front ? N_("The MMU bootloader did not answer. Unplug and replug its micro-USB, press its reset button, then Retry.")
                           : N_("The MMU waits for the computer."));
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
    static std::array<std::array<char, 64>, 4> notes;
    say(notes[0], N_("on slot %d"), 2);
    say(notes[1], N_("position: %d"), 2);
    say(notes[2], N_("on %d, free in %d s"), 2, 97);
    say(notes[3], N_("turns: brush it (stops in %d s)"), 42);
    const bool on = !cleaning && !blocked;
    m.panel[0] = { .title = on ? ui::tr(N_("Pulley (pushes the filament)")) : ui::tr(N_("Pulley")), .columns = 3, .cells = 3 };
    m.panel[0].note = blocked ? ui::tr(blocked) : ui::raw(notes[cleaning ? 3 : 0].data());
    m.panel[0].cell[0] = { .label = ui::tr(N_("Back 10 mm")), .enabled = on, .first = 0 };
    m.panel[0].cell[1] = { .label = ui::tr(N_("Forward 10 mm")), .enabled = on, .first = 1 };
    m.panel[0].cell[2] = { .label = cleaning ? ui::tr(N_("Stop cleaning")) : ui::tr(N_("Clean")), .look = cleaning ? ui::Look::danger : ui::Look::raised, .enabled = !blocked, .first = 2 };
    m.panel[1] = { .title = ui::tr(N_("Selector (picks the spool)")), .note = ui::raw(notes[1].data()), .columns = 6, .cells = 6 };
    m.panel[2] = { .title = ui::tr(N_("Pressure roller (idler)")), .note = on ? ui::raw(notes[2].data()) : ui::tr(N_("free")), .columns = 6, .cells = 6 };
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

// ---- Listes : réglages du MMU, tube, filaments, matière à charger (les textes des menus, au même rendu que menu_od3d.cpp) ----

struct List {
    ui::Chrome chrome;
    std::vector<ui::ListItem> items;
    int first = 0, focus = -1;
    Rect16 rect = layout::list;

    static void item_at(const void *ctx, uint8_t place, ui::ListItem &out) {
        const List &l = *static_cast<const List *>(ctx);
        const int i = l.first + place;
        const auto title = [&l](int k) { return k < 0 || k >= int(l.items.size()) || l.items[k].kind != ui::ListItem::Kind::row; };
        out = l.items[i];
        out.edge = ui::Edge(uint8_t(place == 0 || title(i - 1) ? ui::Edge::first : ui::Edge::middle) | uint8_t(title(i + 1) ? ui::Edge::last : ui::Edge::middle));
        out.state.focused = i == l.focus;
    }
};

ui::ListItem section(const char *msgid) {
    return { .kind = ui::ListItem::Kind::section, .row = { .label = ui::tr(msgid) } };
}

ui::ListItem line(const img::Resource *icon, ui::Text label, ui::Accessory accessory = ui::Accessory::chevron, const char *value = nullptr) {
    return { .kind = ui::ListItem::Kind::row, .row = { .icon = icon, .tile = style::tile_filament, .label = label, .value = value ? ui::raw(value) : ui::Text {}, .accessory = accessory } };
}

void list_page(ui::Canvas &c, const List &l) {
    c.background(ui::Ground::page);
    const int16_t pitch = layout::row_pitch(int(l.items.size()), l.rect.Height());
    const int shown = l.rect.Height() / pitch;
    ui::list(c, { .rect = l.rect, .pitch = pitch, .places = uint8_t(std::min<int>(int(l.items.size()) - l.first, shown + 1)), .count = int(l.items.size()), .first = l.first, .shown = shown, .item = List::item_at, .ctx = &l });
    ui::header(c, l.chrome);
    ui::tab_bar(c, l.chrome);
}

List example_mmu_settings(bool end) {
    using A = ui::Accessory;
    List l { .chrome = chrome_of(ui::tr(N_("MMU settings"))) };
    l.items = { line(&img::arrow_left_16x16, ui::tr(N_("Return")), A::none), section(N_("Operation")), line(&img::spool_16x16, ui::raw("MMU"), A::toggle_on), line(&img::spool_16x16, ui::tr(N_("Cutter")), A::toggle_off),
        line(&img::spool_16x16, ui::tr(N_("Spool Join"))), line(&img::spool_16x16, ui::tr(N_("Stealth Mode")), A::toggle_off),
        section(N_("Tube and speed")), line(&img::metrics_16x16, ui::tr(N_("Front PTFE Length")), A::none, "341 mm"), line(&img::spool_16x16, ui::tr(N_("Measure automatically\nWith a preloaded spool"))),
        line(&img::speed_16x16, ui::raw("Vitesse MMU\n115 mm/s, mesur\xC3\xA9" "e")), line(&img::selftest_16x16, ui::tr(N_("Rub test\nFinds where the filament rubs"))),
        section(N_("Update")), line(&img::spool_16x16, ui::tr(N_("Update the MMU via the front USB\nMMU micro-USB into the front port"))), line(&img::spool_16x16, ui::tr(N_("Update the MMU from a computer\nThe printer stops talking to it"))) };
    l.first = end ? 8 : 0;
    l.focus = end ? 12 : 2;
    return l;
}

List example_tube() {
    List l { .chrome = chrome_of(ui::tr(N_("MMU tube"))) };
    static char result[96];
    std::snprintf(result, sizeof(result), "Derni\xC3\xA8re mesure\nFilament dans l'extrudeur : d\xC3\xA9" "chargez-le");
    l.items = { line(&img::arrow_left_16x16, ui::tr(N_("Return")), ui::Accessory::none), line(&img::metrics_16x16, ui::tr(N_("Front PTFE Length")), ui::Accessory::none, "341 mm"),
        line(&img::warning_16x16, ui::raw(result), ui::Accessory::none), line(&img::wizard_16x16, ui::tr(N_("Measure the tube\nThe MMU loads the spool twice")), ui::Accessory::none) };
    l.focus = 3;
    return l;
}

/// load : le choix de la matière à charger (écran de préchauffage), sinon Réglages › Filaments
List example_filaments(bool load) {
    List l { .chrome = chrome_of(ui::tr(load ? N_("Material to load") : N_("Filaments")), load ? ui::no_tab : uint8_t(3)) };
    const ui::Accessory a = load ? ui::Accessory::none : ui::Accessory::chevron;
    l.items = { line(&img::arrow_left_16x16, ui::tr(N_("Return")), ui::Accessory::none) };
    if (!load) {
        l.items.push_back(section(N_("Materials")));
    }
    static constexpr const char *full[] = { "PLA \xC2\xB7 modifi\xC3\xA9\nBuse 215\xC2\xB0 \xC2\xB7 plateau 60\xC2\xB0 \xC2\xB7 chambre 20\xC2\xB0", "PETG\nBuse 230\xC2\xB0 \xC2\xB7 plateau 85\xC2\xB0", "ASA\nBuse 260\xC2\xB0 \xC2\xB7 plateau 100\xC2\xB0 \xC2\xB7 chambre 45\xC2\xB0" };
    static constexpr const char *brief[] = { "PLA\nBuse 215\xC2\xB0 \xC2\xB7 plateau 60\xC2\xB0", "PETG\nBuse 230\xC2\xB0 \xC2\xB7 plateau 85\xC2\xB0", "ASA\nBuse 260\xC2\xB0 \xC2\xB7 plateau 100\xC2\xB0" };
    for (int i = 0; i < 3; ++i) {
        l.items.push_back(line(&img::spool_16x16, ui::raw(load ? brief[i] : full[i]), a));
    }
    if (load) {
        l.items.push_back(line(&img::settings_16x16, ui::tr(N_("Custom\nYou choose the temperatures")), a));
        l.items.push_back(line(&img::settings_16x16, ui::tr(N_("Show All\nHidden materials too")), a));
        l.rect = layout::list_tall;
    }
    l.focus = 2;
    return l;
}

/// « Préchauffer » : « Refroidir » juste sous « Retour », la molette sur la matière dans la buse
List example_preheat() {
    List l = example_filaments(true);
    l.chrome = chrome_of(ui::tr(N_("Preheating")), ui::no_tab);
    l.items.insert(l.items.begin() + 1, line(&img::temperature_16x16, ui::tr(N_("Cool down")), ui::Accessory::none));
    l.focus = 3;
    return l;
}

List example_preset() {
    List l { .chrome = chrome_of(ui::raw("Filament PLA"), 3) };
    using A = ui::Accessory;
    l.items = { section(N_("Nozzle")), line(&img::nozzle_16x16, ui::raw("Temp\xC3\xA9rature\nmodifi\xC3\xA9 \xC2\xB7 Prusa 215\xC2\xB0" "C"), A::none, "220\xC2\xB0" "C"),
        line(&img::print_16x16, ui::tr(N_("Nozzle has priority\nOff: the file decides")), A::toggle_on), line(&img::nozzle_16x16, ui::raw("Buse en attente\nValeur Prusa"), A::none, "170\xC2\xB0" "C"),
        section(N_("Bed")), line(&img::heatbed_16x16, ui::raw("Temp\xC3\xA9rature\nValeur Prusa"), A::none, "60\xC2\xB0" "C"), line(&img::print_16x16, ui::tr(N_("Bed has priority\nOff: the file decides")), A::toggle_off),
        line(&img::print_16x16, ui::tr(N_("Chamber has priority\nOff: the file decides")), A::toggle_off) };
    l.focus = 3;
    return l;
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
    banc::page("mmu-reglages", list_page, example_mmu_settings(false));
    banc::page("mmu-reglages-bas", list_page, example_mmu_settings(true));
    banc::page("mmu-tube", list_page, example_tube());
    banc::page("filaments", list_page, example_filaments(false));
    banc::page("filament-pla", list_page, example_preset());
    banc::page("matiere-a-charger", list_page, example_filaments(true));
    banc::page("prechauffage", list_page, example_preheat());
}
