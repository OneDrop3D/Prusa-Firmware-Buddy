/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.10, fiche T106) : la famille Atelier dans le banc d'images, avec
/// les vraies fonctions de dessin : l'étagère (MMU à 5 bobines, imprimante sans MMU, INDX à 8 têtes), le choix d'une
/// bobine. Sur l'imprimante l'en-tête et les onglets sont des fenêtres de l'écran : ui::header et ui::tab_bar en tiennent
/// lieu ici.
#include "banc.hpp"

#include <gui/od3d/page_panels_od3d.hpp>
#include <gui/od3d/page_shelf_od3d.hpp>
#include <gui/od3d/page_spool_sheet_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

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

// ---- Étagère ----

ShelfModel::Card card(std::optional<Color> color, uint8_t fill, const char *material, const char *state, Tone tone = Tone::neutral) {
    ShelfModel::Card k { .look = { color, fill }, .tone = tone, .loaded = tone == Tone::accent, .enabled = true };
    set(k.material, material);
    set(k.state, state);
    return k;
}

void mmu_shortcuts(ShelfModel &m) {
    m.shortcuts = { {
        { &img::cycle_16x16, &style::tile_motion, ui::tr(N_("Preload")), ui::tr(N_("All slots")) },
        { &img::move_16x16, &style::tile_motion, ui::tr(N_("Motors")), {}, true, true },
        { &img::user_filament_16x16, &style::tile_filament, ui::tr(N_("Press. adv.")), {}, true, true },
        { &img::settings_16x16, &style::tile, ui::tr(N_("Options")), {}, true, true },
        { &img::info_16x16, &style::tile, ui::tr(N_("MMU info")), {}, true, true },
    } };
    m.shortcut_count = 5;
}

ShelfModel example_shelf() {
    ShelfModel m { .chrome = chrome_of(ui::raw("MMU")), .tools = 5 };
    m.cards[0] = card(std::nullopt, 100, "--", "");
    m.cards[1] = card(Color::from_raw(0xEDEDED), 80, "PLA", "~640 g", Tone::accent); // style: teinte de bobine d'exemple
    m.cards[2] = card(Color::from_raw(0x2F6FD6), 60, "PLA", "~523 g"); // style: teinte de bobine d'exemple
    m.cards[3] = card(Color::from_raw(0x2E9E5B), 35, "PETG", "~309 g"); // style: teinte de bobine d'exemple
    m.cards[4] = card(Color::from_raw(0xD7263D), 10, "PLA", "~119 g", Tone::warning); // style: teinte de bobine d'exemple
    mmu_shortcuts(m);
    m.chrome.focus = ShelfModel::tag_card0 + 2;
    return m;
}

/// La bobine de la buse est presque vide : le triangle, le reste et « Chargé »
ShelfModel example_shelf_low() {
    ShelfModel m = example_shelf();
    m.cards[1] = card(spool::tint::white, 8, "PLA", "~96 g", Tone::warning);
    m.cards[1].loaded = true;
    m.chrome.focus = ShelfModel::tag_card0 + 1;
    return m;
}

/// Le MMU démarre : les bobines éteintes, « Précharger » aussi ; le focus sur un raccourci
ShelfModel example_shelf_starting() {
    ShelfModel m = example_shelf();
    for (auto &k : m.cards) {
        k.enabled = false;
    }
    m.shortcuts[0].enabled = false;
    m.chrome.focus = ShelfModel::tag_shortcut0 + 1;
    return m;
}

/// Sans MMU (désactivé) : la bobine de la buse seule, les raccourcis du MMU restent
ShelfModel example_shelf_no_mmu() {
    ShelfModel m { .chrome = chrome_of(ui::tr(N_("Workshop"))), .tools = 1 };
    m.cards[0] = card(Color::from_raw(0x2F6FD6), 60, "PETG", "~480 g", Tone::accent); // style: teinte de bobine d'exemple
    mmu_shortcuts(m);
    m.chrome.focus = ShelfModel::tag_card0;
    return m;
}

/// INDX à 8 têtes : deux rangées de cartes basses, le seul raccourci Filament
ShelfModel example_shelf_indx() {
    ShelfModel m { .chrome = chrome_of(ui::tr(N_("Workshop"))), .tools = 8 };
    const char *materials[] = { "PLA", "PETG", "ASA", "PLA", "--", "TPU", "PLA", "PC" };
    const uint32_t colors[] = { 0xEDEDED, 0x2F6FD6, 0x2E9E5B, 0xD7263D, 0, 0xF2C230, 0x8E44AD, 0x7F8C8D };
    for (uint8_t i = 0; i < 8; ++i) {
        m.cards[i] = card(colors[i] ? std::optional<Color>(Color::from_raw(colors[i])) : std::nullopt, 70, materials[i], colors[i] ? "~640 g" : ""); // style: teintes de bobine d'exemple
    }
    m.cards[2] = card(Color::from_raw(0x2E9E5B), 70, "ASA", "vert", Tone::accent); // style: teinte de bobine d'exemple
    m.shortcuts[0] = { &img::spool_16x16, &style::tile_filament, ui::tr(N_("Filament")), {}, true, true };
    m.shortcut_count = 1;
    m.chrome.focus = ShelfModel::tag_card0 + 5;
    return m;
}

/// Choix d'une bobine : l'aide en haut, l'étagère dessous, pas de raccourcis
ShelfModel example_slot_pick() {
    ShelfModel m = example_shelf();
    m.chrome.title = ui::raw("Mesurer le PA");
    m.help = ui::raw("Choisissez la bobine \xC3\xA0 mesurer.");
    m.shortcut_count = 0;
    m.chrome.focus = ShelfModel::tag_card0 + 1;
    return m;
}

void shelf_page(ui::Canvas &c, const ShelfModel &m) {
    whole(c, m, draw_shelf);
}

// ---- Paramètres › « Bobines » : la couleur du fichier à côté de la bobine ----

SpoolPair example_pair(uint8_t i) {
    const spool::Look looks[] = { { spool::tint::white, 80 }, { spool::tint::blue, 60 }, { spool::tint::green, 40 }, { spool::tint::black, 100 }, { spool::tint::red, 20 } };
    static const char *const tools[] = { "Outil 1 \xC2\xB7 PLA", "Outil 2 \xC2\xB7 PLA", "Outil 3 \xC2\xB7 PETG", "Outil 4 \xC2\xB7 PLA-CF", "Outil 5 \xC2\xB7 PLA" };
    static const char *const asked[] = { "pas de couleur", "orange", "vert", "noir", "rouge" };
    static const char *const slots[] = { "1 \xC2\xB7 PLA", "3 \xC2\xB7 PLA", "4 \xC2\xB7 PETG", "2 \xC2\xB7 PLA-CF", "5 \xC2\xB7 PLA" };
    static const char *const names[] = { "blanc", "bleu", "vert", "noir", "rouge" };
    const std::optional<Color> files[] = { std::nullopt, Color::from_raw(0xFF8A00), Color::from_raw(0x00B050), Color::from_raw(0x000000), Color::from_raw(0xE02020) }; // style: couleurs de PrusaSlicer d'exemple
    SpoolPair p { .file = files[i], .look = looks[i], .warn = i == 1 };
    set(p.tool, tools[i]);
    set(p.asked, asked[i]);
    set(p.slot, slots[i]);
    set(p.name, names[i]);
    return p;
}

SpoolMapModel example_spool_map(uint8_t count, bool open) {
    SpoolMapModel m { .chrome = chrome_of(ui::tr(N_("Spools")), 1), .count = count, .open = open };
    for (uint8_t i = 0; i < count; ++i) {
        m.pairs[i] = example_pair(i);
    }
    m.chrome.focus = 1;
    return m;
}

void spool_map_page(ui::Canvas &c, const SpoolMapModel &m) {
    whole(c, m, draw_spool_map);
}

/// Le choix de la bobine de l'outil 2 : ce que le fichier demande reste sous les yeux
ShelfModel example_tool_pick() {
    static const SpoolPair pair = example_pair(1);
    ShelfModel m = example_slot_pick();
    m.chrome.title = ui::tr(N_("Which spool?"));
    m.help = ui::tr(N_("Choose a spool of the same material"));
    m.cards[0].enabled = m.cards[3].enabled = false; // vide, PETG
    m.pair = &pair;
    return m;
}

// ---- Fiche d'une bobine ----

struct SheetOnShelf {
    ShelfModel shelf;
    SpoolSheetModel sheet;
};

SheetOnShelf example_sheet(bool empty, bool alert) {
    SheetOnShelf m { .shelf = example_shelf() };
    SpoolSheetModel &s = m.sheet;
    using T = SpoolSheetModel::Tag;
    auto &a = s.actions;
    a[T::tag_calibrate] = { .label = ui::raw("Avance PA 0.0350") };
    a[T::tag_change] = { .label = ui::tr(N_("Change spool")), .icon = &img::spool_16x16 };
    a[T::tag_material] = { .label = ui::tr(N_("Material and color")), .icon = &img::user_filament_16x16 };
    a[T::tag_usage] = { .label = ui::tr(N_("Spool usage")), .icon = alert ? &img::warning_16x16 : &img::info_16x16, .look = alert ? ui::Look::warning : ui::Look::raised };
    a[T::tag_preload] = { .label = ui::tr(N_("Preload")), .look = ui::Look::outline, .enabled = false };
    a[T::tag_eject] = { .label = ui::tr(N_("Eject")), .look = ui::Look::outline, .enabled = false };
    a[T::tag_cut] = { .label = ui::tr(N_("Cut")), .look = ui::Look::outline, .enabled = false };
    a[T::tag_close] = { .label = ui::tr(N_("Close")), .look = ui::Look::outline };
    if (empty) {
        s.look = {};
        set(s.name, "Emplacement 1");
        set(s.status, "Vide");
        s.main_alone = true;
        a[T::tag_main] = { .label = ui::tr(N_("Insert a spool")), .icon = &img::spool_16x16, .look = ui::Look::primary };
        for (uint8_t i = T::tag_calibrate; i < T::tag_close; ++i) {
            a[i].shown = false;
        }
        s.focus = T::tag_main;
        return m;
    }
    s.look = m.shelf.cards[alert ? 4 : 1].look;
    s.loaded = !alert;
    if (alert) {
        set(s.name, "Emplacement 5 \xC2\xB7 PLA rouge");
        set(s.status, "Pas charg\xC3\xA9 \xC2\xB7 ~119 g, bient\xC3\xB4t vide");
        s.warning = true;
        a[T::tag_main] = { .label = ui::tr(N_("Load to nozzle")), .icon = &img::nozzle_16x16, .look = ui::Look::primary };
        a[T::tag_calibrate] = { .label = ui::tr(N_("Calibrate PA")), .look = ui::Look::warning };
    } else {
        set(s.name, "Emplacement 2 \xC2\xB7 PLA blanc");
        set(s.status, "Charg\xC3\xA9 \xC2\xB7 ~640 g \xC2\xB7 215/60\xC2\xB0");
        a[T::tag_main] = { .label = ui::tr(N_("Unload")), .icon = &img::arrow_left_16x16, .look = ui::Look::primary };
    }
    s.focus = alert ? T::tag_usage : T::tag_main;
    return m;
}

/// Comme ui::Sheet : l'écran dessous jusqu'au bas des coins de la feuille (le reste est caché), puis la feuille
void sheet_page(ui::Canvas &c, const SheetOnShelf &m) {
    ui::Canvas above = c.within(ui::sheet_above(spool_sheet::size));
    whole(above, m.shelf, draw_shelf);
    draw_spool_sheet(c, m.sheet);
}

// ---- Trois panneaux : moteurs du MMU, musique des moteurs ----

using Cell = PanelsModel::Cell;

PanelsModel example_motors(bool cleaning) {
    PanelsModel m { .chrome = chrome_of(ui::tr(N_("MMU motors"))) };
    static constexpr const char *numbers[] = { "1", "2", "3", "4", "5" };
    const std::optional<Color> colors[] = { std::nullopt, Color::from_raw(0xEDEDED), Color::from_raw(0x2F6FD6), Color::from_raw(0x2E9E5B), Color::from_raw(0xD7263D) }; // style: teintes de bobine d'exemple
    PanelsModel::Panel &pulley = m.panel[0];
    pulley = { .title = ui::tr(N_("Pulley")), .note = ui::raw(cleaning ? "nettoyage (arr\xC3\xAAt dans 42 s)" : "poulie sur l'emplacement 2"), .columns = 3, .cells = 3 };
    pulley.cell[0] = { .label = ui::raw("10 mm"), .icon = &img::arrow_left_10x16, .enabled = !cleaning, .first = 0 };
    pulley.cell[1] = { .label = ui::raw("10 mm"), .icon = &img::arrow_right_10x16, .enabled = !cleaning, .first = 1 };
    pulley.cell[2] = cleaning ? Cell { .label = ui::tr(N_("Stop cleaning")), .look = ui::Look::danger, .first = 2 } : Cell { .label = ui::tr(N_("Clean")), .first = 2 };
    PanelsModel::Panel &selector = m.panel[1];
    selector = { .title = ui::tr(N_("Selector")), .note = ui::raw("position : 2"), .columns = 6, .cells = 6 };
    for (uint8_t i = 0; i < 5; ++i) {
        selector.cell[i] = { .label = ui::raw(numbers[i]), .spool = { colors[i], 80 }, .has_spool = true, .look = i == 1 ? ui::Look::selected : ui::Look::raised, .enabled = !cleaning, .first = i };
    }
    selector.cell[5] = { .label = ui::tr(N_("Park")), .enabled = !cleaning, .first = 5 };
    PanelsModel::Panel &idler = m.panel[2];
    idler = { .title = ui::tr(N_("Idler")), .note = ui::raw(cleaning ? "galet libre" : "serr\xC3\xA9 sur 2 (libre dans 97 s)"), .columns = 6, .cells = 6 };
    idler.cell[0] = { .label = ui::tr(N_("Free")), .look = cleaning ? ui::Look::selected : ui::Look::raised, .enabled = !cleaning };
    for (uint8_t i = 1; i < 6; ++i) {
        idler.cell[i] = { .label = ui::raw(numbers[i - 1]), .look = !cleaning && i == 2 ? ui::Look::selected : ui::Look::raised, .enabled = !cleaning, .first = i };
    }
    m.chrome.focus = cleaning ? panels::tag(0, 2) : panels::tag(1, 2);
    return m;
}

PanelsModel example_music(bool playing) {
    PanelsModel m { .chrome = chrome_of(ui::tr(N_("Motor music")), 0) };
    PanelsModel::Panel &file = m.panel[0];
    file = { .title = ui::tr(N_("File")), .note = ui::raw("2/5"), .columns = 6, .cells = 3 };
    file.cell[0] = { .icon = &img::arrow_left_10x16, .enabled = !playing, .first = 0 };
    file.cell[1] = { .label = ui::raw("La_Marseillaise.mid"), .text = true, .first = 1, .span = 4 };
    file.cell[2] = { .icon = &img::arrow_right_10x16, .enabled = !playing, .first = 5 };
    PanelsModel::Panel &sound = m.panel[1];
    sound = { .title = ui::tr(N_("Sound settings")), .columns = 3, .cells = 3 };
    sound.cell[0] = { .label = ui::tr(N_("3 voices")), .enabled = !playing, .first = 0 };
    sound.cell[1] = { .label = ui::raw("Vitesse 100%"), .first = 1 };
    sound.cell[2] = { .label = ui::raw("Hauteur +0"), .first = 2 };
    PanelsModel::Panel &play = m.panel[2];
    play = { .title = ui::tr(N_("Playback")), .note = playing ? ui::tr(N_("Playing...")) : ui::Text {}, .columns = 3, .cells = 3 };
    play.cell[0] = { .label = ui::tr(N_("Play")), .icon = &img::print_16x16, .look = ui::Look::primary, .enabled = !playing, .first = 0 };
    play.cell[1] = { .label = ui::tr(N_("Stop")), .icon = &img::cancel_16x16, .look = ui::Look::outline, .enabled = playing, .first = 1 };
    play.cell[2] = { .label = ui::tr(N_("After print")), .first = 2, .accessory = ui::Accessory::toggle_on };
    m.chrome.focus = playing ? panels::tag(2, 1) : panels::tag(2, 0);
    return m;
}

void panels_page(ui::Canvas &c, const PanelsModel &m) {
    whole(c, m, draw_panels);
}

} // namespace

TEST_CASE("od3d banc: workshop family (T106)") {
    banc::page("atelier", shelf_page, example_shelf());
    banc::page("atelier-chargee-basse", shelf_page, example_shelf_low());
    banc::page("atelier-demarrage", shelf_page, example_shelf_starting());
    banc::page("atelier-sans-mmu", shelf_page, example_shelf_no_mmu());
    banc::page("atelier-indx", shelf_page, example_shelf_indx());
    banc::page("choix-bobine", shelf_page, example_slot_pick());
    banc::page("choix-bobine-outil", shelf_page, example_tool_pick());
    banc::page("bobines-fichier", spool_map_page, example_spool_map(5, true));
    banc::page("bobines-fichier-2", spool_map_page, example_spool_map(2, false));
    banc::page("fiche-bobine", sheet_page, example_sheet(false, false));
    banc::page("fiche-bobine-vide", sheet_page, example_sheet(true, false));
    banc::page("fiche-bobine-alerte", sheet_page, example_sheet(false, true));
    banc::page("moteurs-mmu", panels_page, example_motors(false));
    banc::page("moteurs-mmu-nettoyage", panels_page, example_motors(true));
    banc::page("musique", panels_page, example_music(false));
    banc::page("musique-lecture", panels_page, example_music(true));
}

TEST_CASE("od3d banc: spool sheet while printing (UI-33)") {
    // Impression en cours : charger/décharger, changer de bobine et « Matière et couleur » éteints (préchargement,
    // éjection, coupe le sont déjà dans l'exemple) ; le PA, l'utilisation et « Fermer » restent
    using T = SpoolSheetModel::Tag;
    SheetOnShelf idle = example_sheet(false, false);
    idle.sheet.focus = T::tag_usage; // le focus quitte une cible éteinte : le même dans les deux modèles
    SheetOnShelf printing = idle;
    for (const T t : { T::tag_main, T::tag_change, T::tag_material }) {
        printing.sheet.actions[t].enabled = false;
    }
    printing.sheet.actions[T::tag_main].label = ui::raw("D\xC3\xA9" "charger \xC2\xB7 apr\xC3\xA8s l'impression");
    printing.sheet.actions[T::tag_main].icon = nullptr;
    printing.sheet.actions[T::tag_main].look = ui::Look::well;
    banc::page("fiche-bobine-impression", sheet_page, printing);
    banc::only_changes(sheet_page, idle, printing,
        { style::with_ring(spool_sheet::action(T::tag_main)), style::with_ring(spool_sheet::action(T::tag_change)), style::with_ring(spool_sheet::action(T::tag_material)) });
}
