/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.6, fiche T102) : la famille Réglages dans le banc d'images, avec
/// les vraies fonctions de dessin : l'onglet Réglages (page_settings_od3d), les listes G telles que menu_od3d.cpp les
/// décrit à ui::list (une liste à sections qui défile, une liste courte étirée, une liste de 6 lignes, le dialogue de
/// choix), et la feuille de l'éditeur de valeur (page_value_editor_od3d). Sur l'imprimante, l'en-tête et les onglets
/// sont des fenêtres et les valeurs à droite des lignes sont peintes par les éléments de Prusa : ici, ui::header,
/// ui::tab_bar et les valeurs des RowSpec en tiennent lieu.
#include "banc.hpp"

#include <gui/od3d/page_printer_model_od3d.hpp>
#include <gui/od3d/page_settings_od3d.hpp>
#include <gui/od3d/page_update_od3d.hpp>
#include <gui/od3d/page_value_editor_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <vector>

using namespace od3d;

namespace {

using style::Tone;
using Kind = ui::ListItem::Kind;

template <size_t N>
void set(std::array<char, N> &out, const char *s) {
    size_t i = 0;
    for (; s[i] && i + 1 < N; ++i) {
        out[i] = s[i];
    }
    out[i] = '\0';
}

ui::Chrome chrome_of(ui::Text title, uint8_t tab = 3) {
    ui::Chrome ch { .title = title, .has_back = true, .nozzle = 24, .bed = 21, .chamber = 22, .network = &img::lan_16x16, .tab = tab };
    set(ch.clock, "19:43");
    return ch;
}

// ---- L'onglet Réglages ----

SettingsModel example_settings() {
    SettingsModel m { .chrome = chrome_of(ui::tr(N_("Settings"))), .count = 12 };
    m.blocks = { {
        { &img::wizard_16x16, &style::tile_motion, ui::tr(N_("Tuning")), ui::raw("2 \xC3\xA0 faire"), Tone::warning },
        { &img::print_16x16, &style::tile_heat, ui::tr(N_("Printing")), ui::tr(N_("Plate, speed")) },
        { &img::spool_16x16, &style::tile_filament, ui::tr(N_("Filament")), ui::tr(N_("Materials")) },
        { &img::finda_16x16, &style::tile_filament, ui::raw("MMU"), ui::tr(N_("Enabled")) },
        { &img::nozzle_16x16, &style::tile_motion, ui::tr(N_("Hardware")), ui::tr(N_("Head, nozzle")) },
        { &img::enclosure_16x16, &style::tile_heat, ui::tr(N_("Chamber")), ui::tr(N_("Air, lights")) },
        { &img::display_16x16, &style::tile, ui::tr(N_("Display")), ui::raw("L\xC3\xA9gende") },
        { &img::music_16x16, &style::tile, ui::tr(N_("Sound")), ui::tr(N_("Silent")) },
        { &img::lan_16x16, &style::tile_network, ui::tr(N_("Network")), ui::raw("Ethernet") },
        { &img::language_16x16, &style::tile_network, ui::tr(N_("Language")), ui::raw("Fran\xC3\xA7"
                                                                                      "ais") },
        { &img::settings_16x16, &style::tile, ui::tr(N_("System")), ui::tr(N_("To install")), Tone::warning },
        { &img::info_16x16, &style::tile, ui::tr(N_("Info")), ui::raw("9.2.1.58") },
    } };
    m.chrome.focus = 1;
    return m;
}

/// La page entière : sur l'imprimante l'en-tête et les onglets sont des fenêtres de l'écran
void settings_page(ui::Canvas &c, const SettingsModel &m) {
    draw_settings(c, m);
    ui::header(c, m.chrome);
    ui::tab_bar(c, m.chrome);
}

// ---- Le modèle de l'imprimante ----

/// edition : 0 à 2 ; on : pièces cochées (un bit par MachinePart)
PrinterModelModel example_model(uint8_t edition, uint8_t on, bool changed) {
    PrinterModelModel m { .chrome = chrome_of(ui::tr(N_("Model"))) };
    m.editions = { "CORE One", "CORE One+", "CORE One+ Gen2" };
    m.parts = { MachinePart::belts, MachinePart::joints, MachinePart::brush, MachinePart::vent };
    m.edition_count = 3;
    m.part_count = 4;
    m.edition = edition;
    m.on = on;
    m.changed = changed;
    m.chrome.focus = changed ? PrinterModelModel::tag_apply : edition;
    return m;
}

void model_page(ui::Canvas &c, const PrinterModelModel &m) {
    draw_printer_model(c, m);
    ui::header(c, m.chrome);
    ui::tab_bar(c, m.chrome);
}

// ---- Les listes G ----

/// Une liste d'exemple : ses lignes, la première montrée, la ligne ciblée. Les bords des cartes se calculent comme dans
/// menu_od3d.cpp (une carte par groupe de lignes, entre deux titres de section)
struct ExampleList {
    ui::Chrome chrome;
    std::vector<ui::ListItem> items;
    Rect16 rect = layout::list;
    int first = 0;
    int focus = -1;

    ui::ListSpec spec() const {
        const int16_t pitch = layout::row_pitch(int(items.size()), rect.Height());
        const int shown = rect.Height() / pitch;
        const int places = std::min<int>(int(items.size()) - first, shown + 1); // la ligne coupée en bas
        return { .rect = rect, .pitch = pitch, .places = uint8_t(places), .count = int(items.size()), .first = first, .shown = shown, .item = item_at, .ctx = this };
    }

    static void item_at(const void *ctx, uint8_t place, ui::ListItem &out) {
        const ExampleList &l = *static_cast<const ExampleList *>(ctx);
        const int i = l.first + place;
        const auto is_title = [&l](int k) { return k >= 0 && k < int(l.items.size()) && l.items[k].kind != Kind::row; };
        out = l.items[i];
        const bool first = place == 0 || is_title(i - 1);
        const bool last = i + 1 == int(l.items.size()) || is_title(i + 1);
        out.edge = ui::Edge(uint8_t(first ? ui::Edge::first : ui::Edge::middle) | uint8_t(last ? ui::Edge::last : ui::Edge::middle));
        out.state.focused = i == l.focus;
    }
};

ui::ListItem title(ui::Text t) {
    return { .kind = Kind::section, .row = { .label = t } };
}

ui::ListItem note(ui::Text t, Tone tone = Tone::neutral) {
    return { .kind = Kind::note, .row = { .label = t, .tone = tone } };
}

ui::ListItem line(const img::Resource *icon, Color tile, const char *label, const char *value = nullptr, ui::Accessory acc = ui::Accessory::none) {
    return { .kind = Kind::row, .row = { .icon = icon, .tile = tile, .label = ui::raw(label), .value = value ? ui::raw(value) : ui::Text {}, .accessory = acc } };
}

/// La même avec le vrai texte (msgid) ; no_icon : une liste sans tuiles, comme menu_od3d.cpp la décrit quand moins de la moitié de
/// ses lignes ont une icône à elles
ui::ListItem real(const img::Resource *icon, Color tile, const char *msgid, const char *value = nullptr, ui::Accessory acc = ui::Accessory::none) {
    ui::ListItem it = line(icon, tile, "", value, acc);
    it.row.label = ui::tr(msgid);
    return it;
}
constexpr const img::Resource *no_icon = nullptr;

void list_page(ui::Canvas &c, const ExampleList &l) {
    c.background(ui::Ground::page);
    const ui::ListSpec spec = l.spec();
    ui::list(c, spec);
    ui::header(c, l.chrome);
    ui::tab_bar(c, l.chrome); // rien sans onglets (dialogue de choix)
}

/// Réglages › Impression : quatre sections, 18 places, défile
ExampleList example_printing() {
    using A = ui::Accessory;
    ExampleList l { .chrome = chrome_of(ui::tr(N_("Print jobs"))) };
    const Color heat = style::tile_heat;
    l.items = {
        title(ui::tr(N_("At start"))),
        real(&img::heatbed_16x16, heat, N_("Build plate\nPrusa, Bambu 257 mm, CryoGrip"), nullptr, A::chevron),
        real(&img::heatbed_16x16, heat, N_("Bed heat soak\nOff: faster, uneven 1st layer"), nullptr, A::toggle_on),
        real(&img::nozzle_16x16, heat, N_("Nozzle settle wait\nOff: no pause at each heat-up"), nullptr, A::toggle_off),
        real(&img::heatbed_16x16, heat, N_("Reuse bed mesh\nCan be changed before each print"), "24 h max", ui::Accessory::chevron),
        real(&img::heatbed_16x16, heat, N_("Redo bed mesh\nFull probing at the next print")),
        real(&img::calibrate_white_16x16, style::tile_motion, N_("Pen holder mounted\nThe printer allows for its weight"), nullptr, A::toggle_off),
        real(&img::print_16x16, style::tile, N_("3D prints with pen holder\nTurn off if it touches on the right"), nullptr, A::toggle_on),
        title(ui::tr(N_("While printing"))),
        real(&img::temperature_16x16, heat, N_("Nozzle temperature\nExpansion, PID or MPC control"), nullptr, A::chevron),
        real(&img::fan_16x16, heat, N_("Fan lead\nPrint fan speeds up to 1 s early"), "0.4 s"),
        real(&img::print_16x16, style::tile, N_("Clean resume\nPrime inside the infill first"), nullptr, A::chevron),
        title(ui::tr(N_("Unlock the printer"))),
        real(&img::print_16x16, style::tile, N_("Speed limits\nTop speed allowed"), "Normal (Prusa)", ui::Accessory::chevron),
        title(ui::tr(N_("Prusa functions"))),
        real(&img::settings_16x16, style::tile, N_("Printer functions\nStealth mode, sensors, alerts, crashes"), nullptr, A::chevron),
    };
    l.focus = 3;
    return l;
}

/// La même, défilée jusqu'en bas
ExampleList example_printing_end() {
    ExampleList l = example_printing();
    l.first = 11;
    l.focus = 13;
    return l;
}

/// La même pendant une impression, au milieu : la ligne éteinte montre sa raison à la place de l'explication
ExampleList example_printing_locked() {
    ExampleList l = example_printing();
    l.first = 5;
    l.focus = 7;
    l.items[6] = line(&img::calibrate_white_16x16, style::tile_motion, "Porte-stylo mont\xC3\xA9\nImpression en cours", nullptr, ui::Accessory::toggle_off);
    l.items[6].state.disabled = true;
    return l;
}

/// Réglages › Réseau : l'adresse, PrusaLink et Connect sans les ouvrir
ExampleList example_network() {
    using A = ui::Accessory;
    ExampleList l { .chrome = chrome_of(ui::tr(N_("Network"))) };
    const Color net = style::tile_network;
    l.items = {
        title(ui::tr(N_("Connection"))),
        real(&img::transfer_icon_16x16, style::tile, N_("Active Interface"), "Ethernet"),
        line(&img::info_16x16, style::tile, "\xC3\x89tat du r\xC3\xA9seau\nAdresse 192.168.1.20", nullptr, A::chevron),
        real(&img::wifi_16x16, net, N_("Wi-Fi"), nullptr, A::chevron),
        real(&img::lan_16x16, net, N_("Ethernet"), nullptr, A::chevron),
        title(ui::tr(N_("Services"))),
        real(&img::connect_16x16, net, N_("Prusa Connect\nOff: follow it over the internet"), nullptr, A::chevron),
        real(&img::display_16x16, style::tile, N_("PrusaLink\nOn: web page on your network"), nullptr, A::chevron),
        real(&img::transfer_icon_16x16, net, N_("Pair PrintForge\n6-digit code to pair PrintForge")),
    };
    l.focus = 2;
    return l;
}

ExampleList example_network_end() {
    ExampleList l = example_network();
    l.first = 4;
    l.focus = 7;
    return l;
}

/// Réglages › Système
ExampleList example_system() {
    using A = ui::Accessory;
    ExampleList l { .chrome = chrome_of(ui::tr(N_("System"))) };
    l.items = {
        line(&img::cycle_16x16, style::tile_motion, "Mise \xC3\xA0 jour\nVersion 9.2.1.60 \xC3\xA0 installer", nullptr, A::chevron),
        real(&img::folder_full_16x16, style::tile, N_("Load Settings From File")),
        real(&img::selftest_16x16, style::tile_motion, N_("Diagnostics\nLogs, crash dump, metrics (support)"), nullptr, A::chevron),
        real(&img::padlock_16x16, style::tile, N_("Encryption"), nullptr, A::chevron),
        real(&img::warning_16x16, style::tile, N_("Factory Reset"), nullptr, A::chevron),
    };
    l.focus = 0;
    return l;
}

/// Réglages › Système › Mise à jour : ce qu'on vient faire d'abord
/// Réglages › Système › Mise à jour (page_update_od3d.hpp)
UpdateModel example_update(const char *version, const char *state, int8_t percent, Tone tone, std::array<ui::StepSpec::Mark, 3> steps, UpdateModel::Action action, bool can_act = true) {
    UpdateModel m { .chrome = chrome_of(ui::tr(N_("Update"))), .percent = percent, .tone = tone, .steps = steps, .action = action, .can_act = can_act, .automatic = true };
    set(m.version, version);
    set(m.state, state);
    m.chrome.focus = UpdateModel::tag_action;
    return m;
}

void update_page_(ui::Canvas &c, const UpdateModel &m) {
    draw_update(c, m);
    ui::header(c, m.chrome);
    ui::tab_bar(c, m.chrome);
}

/// Réglages › Info
ExampleList example_info() {
    using A = ui::Accessory;
    ExampleList l { .chrome = chrome_of(ui::tr(N_("Info"))) };
    l.items = {
        real(&img::metrics_16x16, style::tile, N_("Print Statistics"), nullptr, A::chevron),
        real(&img::info_16x16, style::tile, N_("Network Status"), nullptr, A::chevron),
        real(&img::temperature_16x16, style::tile_heat, N_("Sensor Info"), nullptr, A::chevron),
        real(&img::settings_16x16 /* cpu_16x16 sur l.imprimante, pas dans le banc */, style::tile, N_("Version Info"), nullptr, A::chevron),
        real(&img::question_16x16, style::tile, N_("Firmware Update"), nullptr, A::chevron),
    };
    l.focus = 0;
    return l;
}

/// Impression › Fonctions de l'imprimante : aucune icône à elles, donc pas de tuiles
ExampleList example_functions(int first) {
    using A = ui::Accessory;
    ExampleList l { .chrome = chrome_of(ui::raw("Fonctions Prusa")) };
    const Color t = style::tile;
    l.items = {
        title(ui::tr(N_("Machine"))),
        real(no_icon, t, N_("Stealth Mode"), nullptr, A::toggle_off),
        title(ui::tr(N_("Filament"))),
        real(no_icon, t, N_("Filament Autoloading"), nullptr, A::toggle_on),
        real(no_icon, t, N_("Nozzle Cleaning Retraction"), nullptr, A::toggle_on),
        real(no_icon, t, N_("Stuck Filament Detection"), nullptr, A::toggle_on),
        title(ui::tr(N_("Printer alerts"))),
        real(no_icon, t, N_("Runout Reaction"), "Tout de suite"),
        real(no_icon, t, N_("G-Code Checks"), nullptr, A::chevron),
        real(no_icon, t, N_("Verify GCode"), nullptr, A::toggle_on),
        real(no_icon, t, N_("Fan Check"), nullptr, A::toggle_on),
    };
    l.first = first;
    l.focus = first + 1;
    return l;
}

/// Réglages › Écran
ExampleList example_display() {
    using A = ui::Accessory;
    ExampleList l { .chrome = chrome_of(ui::tr(N_("Display"))) };
    const Color t = style::tile;
    l.items = {
        title(ui::tr(N_("Appearance"))),
        real(no_icon, t, N_("Theme"), nullptr, A::chevron),
        real(no_icon, t, N_("Display Brightness"), "100 %"),
        real(no_icon, t, N_("Lights Dimming"), "Jamais"),
        real(no_icon, t, N_("Display Dimming"), nullptr, A::toggle_off),
        title(ui::tr(N_("Use"))),
        real(no_icon, t, N_("Sleep mode\nScreen, lights, heaters, motors"), nullptr, A::chevron),
    };
    l.items[4].row.label = ui::raw("Assombrir aussi l'\xC3\xA9"
                                   "cran\nActivez d'abord le r\xC3\xA9glage au-dessus");
    l.items[4].state.disabled = true;
    l.focus = 1;
    return l;
}

/// Écran › Mode veille : 10 lignes, trois sections (T102)
ExampleList example_sleep() {
    ExampleList l { .chrome = chrome_of(ui::tr(N_("Sleep mode"))) };
    const Color t = style::tile;
    l.items = {
        title(ui::tr(N_("When"))),
        line(&img::settings_16x16, t, "Mode veille", nullptr, ui::Accessory::toggle_on),
        line(&img::settings_16x16, t, "D\xC3\xA9lai\nSans toucher ni impression", "30 min"),
        title(ui::tr(N_("What sleeps"))),
        line(&img::settings_16x16, t, "\xC3\x89"
                                      "cran",
            nullptr, ui::Accessory::toggle_on),
        line(&img::settings_16x16, t, "Lumi\xC3\xA8re", nullptr, ui::Accessory::toggle_on),
        line(&img::temperature_16x16, style::tile_heat, "Chauffes", nullptr, ui::Accessory::toggle_off),
    };
    l.focus = 2;
    return l;
}

/// Réglages › Plateau : 3 lignes étirées (60 px)
ExampleList example_plate() {
    ExampleList l { .chrome = chrome_of(ui::tr(N_("Build plate"))) };
    const Color heat = style::tile_heat;
    l.items = {
        real(&img::heatbed_16x16, heat, N_("Plate on the bed\nCold plates: cooler bed"), "CryoGrip"),
        line(&img::heatbed_16x16, heat, "D\xC3\xA9"
                                        "calage Z\nPropre \xC3\xA0 ce plateau",
            "+0.020 mm"),
        line(&img::heatbed_16x16, heat, "Maillage\nGard\xC3\xA9 24 h", nullptr, ui::Accessory::chevron),
    };
    l.focus = 0;
    return l;
}

/// Réglages › Chambre : 6 lignes, deux sections, tiennent sans défiler (38 px)
ExampleList example_chamber() {
    ExampleList l { .chrome = chrome_of(ui::tr(N_("Chamber"))) };
    const Color heat = style::tile_heat;
    l.items = {
        title(ui::tr(N_("Air"))),
        line(&img::fan_16x16, heat, "Filtration", nullptr, ui::Accessory::chevron),
        line(&img::enclosure_16x16, heat, "Climat de la chambre\nRecettes par mati\xC3\xA8re, descente douce", nullptr, ui::Accessory::chevron),
        title(ui::tr(N_("Lights and camera"))),
        line(&img::settings_16x16, style::tile, "Lumi\xC3\xA8res", "80 %"),
        line(&img::settings_16x16, style::tile, "Cam\xC3\xA9ra USB", nullptr, ui::Accessory::toggle_on),
    };
    l.focus = 4;
    return l;
}

/// Réglages › MMU (UI-32) : pendant une impression, la ligne « MMU » (M709 S0) est éteinte ; la molette la saute
ExampleList example_mmu(bool printing) {
    ExampleList l { .chrome = chrome_of(ui::raw("MMU")) };
    const Color f = style::tile_filament;
    l.items = {
        title(ui::tr(N_("Operation"))),
        line(&img::spool_16x16, f, "MMU", nullptr, ui::Accessory::toggle_on),
        line(&img::spool_16x16, f, "Coupe-filament", nullptr, ui::Accessory::toggle_off),
        line(&img::cycle_16x16, f, "Relais de bobine\nBobine vide : une autre prend le relais", nullptr, ui::Accessory::chevron),
        title(ui::tr(N_("Hardware"))),
        line(&img::spool_16x16, f, "Mat\xC3\xA9riel du MMU", nullptr, ui::Accessory::chevron),
        line(&img::spool_16x16, f, "MMU par l'USB", nullptr, ui::Accessory::chevron),
    };
    l.items[1].state.disabled = printing;
    l.focus = 2;
    return l;
}

/// Écran › Son en mode Silencieux : l'avertissement en haut, une note sous le mode
ExampleList example_sound() {
    ExampleList l { .chrome = chrome_of(ui::tr(N_("Sound"))) };
    l.items = {
        note(ui::raw("Le mode Silencieux coupe aussi\nles sons de l'interface."), Tone::warning),
        title(ui::tr(N_("Printer alerts"))),
        line(&img::music_16x16, style::tile, "Mode sonore", "Silencieux"),
        note(ui::raw("Aucun son, sauf les alertes\ncritiques.")),
        title(ui::tr(N_("Interface"))),
        line(&img::music_16x16, style::tile, "Sons de l'interface", nullptr, ui::Accessory::toggle_on),
        line(&img::music_16x16, style::tile, "Clic au toucher", nullptr, ui::Accessory::toggle_off),
    };
    l.focus = 2;
    return l;
}

/// Une ligne à choix (Réutiliser le maillage) : en-tête avec la flèche, pas d'onglets, pas de ligne « Retour », la liste
/// jusqu'en bas
ExampleList example_choice() {
    ExampleList l { .chrome = chrome_of(ui::tr(N_("Reuse bed mesh\nCan be changed before each print")), ui::no_tab), .rect = layout::list_tall };
    const char *const choices[] = { "Jamais", "1 h max", "4 h max", "24 h max", "Toujours" };
    for (const char *ch : choices) {
        l.items.push_back(line(nullptr, style::tile, ch));
    }
    l.items[3].row.selected = true;
    l.focus = 1; // la molette est ailleurs que sur le choix en place
    return l;
}

// ---- La feuille de l'éditeur de valeur, sur la liste du mode veille ----

struct SheetExample {
    ExampleList under;
    ValueModel value;
};

SheetExample example_value(bool at_min) {
    SheetExample s { .under = example_sleep() };
    s.value.label = ui::raw("D\xC3\xA9lai");
    s.value.unit = ui::raw("min");
    set(s.value.digits, at_min ? "1" : "30");
    set(s.value.low, "1");
    set(s.value.high, "120");
    s.value.permille = at_min ? 0 : 250;
    s.value.can_lower = !at_min;
    return s;
}

SheetExample example_value_special() {
    SheetExample s { .under = example_sleep() };
    s.value.label = ui::raw("Temp\xC3\xA9rature de la buse");
    s.value.unit = ui::raw("Arr\xC3\xAAt");
    set(s.value.low, "30");
    set(s.value.high, "290");
    s.value.can_lower = false;
    return s;
}

void sheet_page(ui::Canvas &c, const SheetExample &s) {
    ui::Canvas above = c.within(ui::sheet_above(value_sheet::size));
    list_page(above, s.under);
    draw_value_editor(c, s.value);
}

} // namespace

TEST_CASE("od3d banc: settings family (T102)") {
    banc::page("reglages", settings_page, example_settings());
    SettingsModel no_mmu = example_settings();
    std::copy(no_mmu.blocks.begin() + 4, no_mmu.blocks.end(), no_mmu.blocks.begin() + 3); // sans MMU : 11 blocs
    no_mmu.count = 11;
    banc::page("reglages-sans-mmu", settings_page, no_mmu);
    banc::page("modele", model_page, example_model(0, 0, false));
    banc::page("modele-gen2", model_page, example_model(2, 0b1111, true));
    banc::page("modele-gen2-sans-aeration", model_page, example_model(2, 0b0111, true));
    PrinterPassModel pass { .before = "CORE One", .after = "CORE One+ Gen2", .on_after = 0b0111 };
    banc::page("passage-avant", draw_printer_pass, pass);
    pass.rising = pass.done = true;
    banc::page("passage-apres", draw_printer_pass, pass);
    banc::page("liste-sections", list_page, example_printing());
    banc::page("liste-sections-bas", list_page, example_printing_end());
    banc::page("liste-grisee", list_page, example_printing_locked());
    banc::page("liste-reseau", list_page, example_network());
    banc::page("liste-reseau-bas", list_page, example_network_end());
    banc::page("liste-systeme", list_page, example_system());
    using Mark = ui::StepSpec::Mark;
    using Action = UpdateModel::Action;
    banc::page("mise-a-jour", update_page_, example_update("9.2.1.59", "\xC3\x80 jour : version 9.2.1.59", 100, Tone::ok, { Mark::done, Mark::todo, Mark::todo }, Action::check));
    banc::page("mise-a-jour-telecharge", update_page_, example_update("9.2.1.60", "T\xC3\xA9l\xC3\xA9"
                                                                                  "chargement : 45 %",
                                                           45, Tone::accent, { Mark::done, Mark::current, Mark::todo }, Action::check, false));
    banc::page("mise-a-jour-prete", update_page_, example_update("9.2.1.60", "Attend que l'imprimante soit au repos et froide", 100, Tone::accent, { Mark::done, Mark::done, Mark::current }, Action::install));
    banc::page("mise-a-jour-echec", update_page_, example_update("9.2.1.59", "La cl\xC3\xA9 USB refuse l'\xC3\xA9"
                                                                             "criture",
                                                      100, Tone::danger, { Mark::done, Mark::failed, Mark::todo }, Action::check));
    banc::page("liste-info", list_page, example_info());
    banc::page("liste-fonctions", list_page, example_functions(0));
    banc::page("liste-fonctions-bas", list_page, example_functions(5));
    banc::page("liste-ecran", list_page, example_display());
    banc::page("liste-veille", list_page, example_sleep());
    banc::page("liste-courte", list_page, example_plate());
    banc::page("liste-6-lignes", list_page, example_chamber());
    banc::page("liste-notes", list_page, example_sound());
    banc::page("liste-choix", list_page, example_choice());
    banc::page("feuille-valeur", sheet_page, example_value(false));
    banc::page("feuille-valeur-butee", sheet_page, example_value(true));
    SheetExample pressed = example_value(false);
    pressed.value.pressed = value_sheet::key_plus;
    banc::page("feuille-valeur-doigt", sheet_page, pressed);
    banc::page("feuille-valeur-speciale", sheet_page, example_value_special());
    // Live Z : le sens de « - » et de « + » dans le titre, la barre à ±0,1 mm de la valeur de départ
    SheetExample live = example_value(false);
    live.value.label = ui::tr(N_("Live Z: - closer to the bed, + farther"));
    live.value.unit = ui::raw("mm");
    set(live.value.digits, "-0.025");
    set(live.value.low, "-0.100");
    set(live.value.high, "+0.100");
    live.value.permille = 375;
    banc::page("feuille-valeur-live-z", sheet_page, live);
}

TEST_CASE("od3d banc: MMU list while printing (UI-32)") {
    const ExampleList idle = example_mmu(false);
    const ExampleList printing = example_mmu(true);
    banc::page("liste-mmu-impression", list_page, printing);
    const int16_t pitch = layout::row_pitch(int(idle.items.size()), idle.rect.Height());
    banc::only_changes(list_page, idle, printing, { layout::list_row(idle.rect, pitch, 1) });
}

TEST_CASE("od3d banc: settings while printing (UI-32, revue)") {
    // Matériel (buse, type d'imprimante, courroies, tube du MMU) et Système (réinitialisation, chargement de réglages) :
    // des menus de Prusa sans garde, qu'il n'ouvre pas pendant une impression ; les autres blocs restent
    const SettingsModel idle = example_settings();
    SettingsModel printing = idle;
    constexpr uint8_t hardware = 4, system = 10;
    for (const uint8_t b : { hardware, system }) {
        printing.blocks[b].enabled = false;
        printing.blocks[b].state = ui::tr(N_("Later"));
    }
    banc::page("reglages-impression", settings_page, printing);
    banc::only_changes(settings_page, idle, printing, { style::with_ring(settings_block(hardware)), style::with_ring(settings_block(system)) });
}
