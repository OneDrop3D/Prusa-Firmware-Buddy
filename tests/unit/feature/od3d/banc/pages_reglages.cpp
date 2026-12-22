/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.6, fiche T102) : la famille Réglages dans le banc d'images, avec
/// les vraies fonctions de dessin : l'onglet Réglages (page_settings_od3d), les listes G telles que menu_od3d.cpp les
/// décrit à ui::list (une liste à sections qui défile, une liste courte étirée, une liste de 6 lignes, le dialogue de
/// choix), et la feuille de l'éditeur de valeur (page_value_editor_od3d). Sur l'imprimante, l'en-tête et les onglets
/// sont des fenêtres et les valeurs à droite des lignes sont peintes par les éléments de Prusa : ici, ui::header,
/// ui::tab_bar et les valeurs des RowSpec en tiennent lieu.
#include "banc.hpp"

#include <gui/od3d/page_settings_od3d.hpp>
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
        { &img::print_16x16, &style::tile_heat, ui::tr(N_("Printing")), ui::tr(N_("Functions")) },
        { &img::spool_16x16, &style::tile_filament, ui::tr(N_("Filament")), ui::tr(N_("Presets")) },
        { &img::finda_16x16, &style::tile_filament, ui::raw("MMU"), ui::tr(N_("Enabled")) },
        { &img::nozzle_16x16, &style::tile_motion, ui::tr(N_("Hardware")), ui::tr(N_("Head, nozzle")) },
        { &img::enclosure_16x16, &style::tile_heat, ui::tr(N_("Chamber")), ui::tr(N_("Air, lights")) },
        { &img::display_16x16, &style::tile, ui::tr(N_("Display")), ui::raw("L\xC3\xA9gende") },
        { &img::music_16x16, &style::tile, ui::tr(N_("Sound")), ui::tr(N_("Silent")) },
        { &img::lan_16x16, &style::tile_network, ui::tr(N_("Network")), ui::raw("Ethernet") },
        { &img::language_16x16, &style::tile_network, ui::tr(N_("Language")), ui::raw("Fran\xC3\xA7" "ais") },
        { &img::settings_16x16, &style::tile, ui::tr(N_("System")), ui::tr(N_("Diagnostics")) },
        { &img::info_16x16, &style::tile, ui::tr(N_("Info")), ui::raw("9.1.0") },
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

void list_page(ui::Canvas &c, const ExampleList &l) {
    c.background(ui::Ground::page);
    const ui::ListSpec spec = l.spec();
    ui::list(c, spec);
    ui::header(c, l.chrome);
    ui::tab_bar(c, l.chrome); // rien sans onglets (dialogue de choix)
}

/// Réglages › Impression : trois sections, 13 places, défile
ExampleList example_printing() {
    ExampleList l { .chrome = chrome_of(ui::tr(N_("Printing"))) };
    const Color heat = style::tile_heat;
    l.items = {
        title(ui::tr(N_("At start"))),
        line(&img::heatbed_16x16, heat, "Plateau\nPrusa, Bambu 257 mm, CryoGrip", nullptr, ui::Accessory::chevron),
        line(&img::heatbed_16x16, heat, "Absorption du plateau\nCoup\xC3\xA9" "e : rapide, 1re couche in\xC3\xA9" "gale", nullptr, ui::Accessory::toggle_on),
        line(&img::nozzle_16x16, heat, "Stabilisation de la buse\nCoup\xC3\xA9" "e : pas de pause de 5 s", nullptr, ui::Accessory::toggle_off),
        line(&img::heatbed_16x16, heat, "R\xC3\xA9utiliser le maillage\nModifiable avant chaque impression", "24 h max"),
        line(&img::heatbed_16x16, heat, "Refaire le maillage\nPalpage complet \xC3\xA0 la prochaine impression"),
        title(ui::tr(N_("While printing"))),
        line(&img::nozzle_16x16, heat, "Temp\xC3\xA9rature de la buse", nullptr, ui::Accessory::chevron),
        line(&img::fan_16x16, heat, "Avance du ventilateur", "0.4 s"),
        line(&img::print_16x16, style::tile, "Reprise propre", nullptr, ui::Accessory::chevron),
        title(ui::tr(N_("Prusa functions"))),
        line(&img::settings_16x16, style::tile, "Fonctions de l'imprimante", nullptr, ui::Accessory::chevron),
    };
    l.focus = 3;
    return l;
}

/// La même, défilée jusqu'en bas : le titre « Pendant l'impression » en haut, la dernière carte entière
ExampleList example_printing_end() {
    ExampleList l = example_printing();
    l.first = 6;
    l.focus = 9;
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
        line(&img::settings_16x16, t, "\xC3\x89" "cran", nullptr, ui::Accessory::toggle_on),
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
        line(&img::heatbed_16x16, heat, "Plateau pos\xC3\xA9\nCelui sur l'imprimante", "CryoGrip"),
        line(&img::heatbed_16x16, heat, "D\xC3\xA9" "calage Z\nPropre \xC3\xA0 ce plateau", "+0.020 mm"),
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
    banc::page("liste-sections", list_page, example_printing());
    banc::page("liste-sections-bas", list_page, example_printing_end());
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
    printing.blocks[hardware].enabled = printing.blocks[system].enabled = false;
    banc::page("reglages-impression", settings_page, printing);
    banc::only_changes(settings_page, idle, printing, { style::with_ring(settings_block(hardware)), style::with_ring(settings_block(system)) });
}
