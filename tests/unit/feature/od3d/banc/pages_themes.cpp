/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.13, fiche T109) : les thèmes dans le banc d'images.
/// - Une planche par thème, dans les 28 : l'accueil (MMU3), l'accueil d'une INDX à 8 têtes et celui d'une seule bobine
///   (cartes larges : les zones calmes de leurs textes), et une liste (Réglages › Écran). C'est le contrôle visuel des
///   thèmes : chaque texte y est mesuré (4,5:1).
/// - Le choix du thème (page_themes_od3d) avec 2, 5, 6, 7 et 12 tuiles : catégories, écuries, pilotes, ambiances,
///   équipes de France, fichiers de la clé.
/// Sur l'imprimante, l'en-tête et les onglets sont des fenêtres et chaque vignette une fenêtre directe posée sur sa case :
/// ici ui::header, ui::tab_bar et Canvas::pixels (la vignette lue dans tiles.art par theme::Tile) en tiennent lieu.
#include "banc.hpp"

#include <gui/od3d/page_home_od3d.hpp>
#include <gui/od3d/page_themes_od3d.hpp>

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

// ---- Accueil ----

HomeModel::Spool spool(std::optional<Color> color, uint8_t percent, const char *label, const char *state, Tone tone = Tone::neutral) {
    HomeModel::Spool s { .look = { color, percent }, .tone = tone, .loaded = tone == Tone::accent, .low = tone == Tone::warning };
    set(s.label, label);
    set(s.state, state);
    return s;
}

HomeModel home_base() {
    HomeModel m {};
    m.chrome = { .title = ui::tr(N_("Home")), .nozzle = 215, .bed = 60, .chamber = 35, .network = &img::lan_16x16, .tab = 0 };
    set(m.chrome.clock, "19:43");
    m.temps_icon = &img::temperature_16x16;
    set(m.temps_sub, "Stables");
    m.files_sub = ui::raw("USB");
    m.file = HomeModel::File::no_file; // la case montre la scène du thème
    m.scene = true;
    return m;
}

/// MMU3 : 5 bobines, la 2e chargée ; un fichier sans vignette (la scène dans la case), sa durée et son poids sur le verre
HomeModel example_mmu() {
    HomeModel m = home_base();
    m.file = HomeModel::File::file;
    m.no_thumb = true;
    m.name = ui::raw("Support de bobine");
    set(m.facts[0], "2 h 14");
    set(m.facts[1], "35 g");
    m.mmu = m.mmu_label = true;
    m.spool_count = 5;
    m.spools[0] = spool(std::nullopt, 100, "1 -", "Vide");
    m.spools[1] = spool(Color::from_raw(0xEDEDED), 80, "2 PLA", "Charg\xC3\xA9", Tone::accent); // style: teinte de bobine d'exemple
    m.spools[2] = spool(Color::from_raw(0x2F6FD6), 60, "3 PLA", "~523 g"); // style: teinte de bobine d'exemple
    m.spools[3] = spool(Color::from_raw(0x2E9E5B), 35, "4 PETG", "~309 g"); // style: teinte de bobine d'exemple
    m.spools[4] = spool(Color::from_raw(0xD7263D), 2, "5 PLA", "~21 g", Tone::warning); // style: teinte de bobine d'exemple
    m.chrome.focus = HomeModel::tag_files;
    return m;
}

/// INDX 8 têtes : deux rangées de cartes basses (la rangée du haut a ses textes hors des zones calmes du contrat)
HomeModel example_indx8() {
    HomeModel m = home_base();
    m.spool_count = 8;
    const char *const names[] = { "1 PLA", "2 PLA", "3 PETG", "4 ASA", "5 PLA", "6 Vide", "7 PETG", "8 PLA" };
    const uint32_t tints[] = { 0xEDEDED, 0x2F6FD6, 0x2E9E5B, 0xF2C14E, 0xD7263D, 0, 0x8E44AD, 0x1B1C1E }; // style: teintes de bobine d'exemple
    for (size_t i = 0; i < 8; ++i) {
        m.spools[i] = spool(tints[i] ? std::optional<Color>(Color::from_raw(tints[i])) : std::nullopt, 90, names[i], "", i == 2 ? Tone::accent : Tone::neutral); // style: teinte de bobine d'exemple
    }
    m.chrome.focus = HomeModel::tag_spool0 + 1;
    return m;
}

/// Une seule bobine : la carte large (matière en gras, état dessous)
HomeModel example_single() {
    HomeModel m = home_base();
    m.mmu = true;
    m.spool_count = 1;
    m.spools[0] = spool(Color::from_raw(0xD7263D), 70, "PETG", "~640 g"); // style: teinte de bobine d'exemple
    m.chrome.focus = HomeModel::tag_spool0;
    return m;
}

void home_page(ui::Canvas &c, const HomeModel &m) {
    draw_home(c, m);
    ui::header(c, m.chrome);
    ui::tab_bar(c, m.chrome);
}

// ---- Une liste : Réglages › Écran ----

struct ExampleList {
    ui::Chrome chrome;
    std::vector<ui::ListItem> items;
    int focus = -1;

    static void item_at(const void *ctx, uint8_t place, ui::ListItem &out) {
        const ExampleList &l = *static_cast<const ExampleList *>(ctx);
        const auto is_title = [&l](int k) { return k >= 0 && k < int(l.items.size()) && l.items[k].kind != Kind::row; };
        out = l.items[place];
        const bool first = place == 0 || is_title(place - 1);
        const bool last = place + 1 == int(l.items.size()) || is_title(place + 1);
        out.edge = ui::Edge(uint8_t(first ? ui::Edge::first : ui::Edge::middle) | uint8_t(last ? ui::Edge::last : ui::Edge::middle));
        out.state.focused = place == l.focus;
    }
};

ui::ListItem title(const char *msgid) {
    return { .kind = Kind::section, .row = { .label = ui::tr(msgid) } };
}

ui::ListItem line(const img::Resource *icon, const char *label, const char *value = nullptr, ui::Accessory acc = ui::Accessory::none) {
    return { .kind = Kind::row, .row = { .icon = icon, .tile = style::tile, .label = ui::raw(label), .value = value ? ui::raw(value) : ui::Text {}, .accessory = acc } };
}

/// Construite une fois le thème en place : style::tile est une couleur de la palette
ExampleList display_list() {
    ExampleList l { .chrome = { .title = ui::tr(N_("Display")), .has_back = true, .nozzle = 24, .bed = 21, .chamber = 22, .network = &img::lan_16x16, .tab = 3 } };
    set(l.chrome.clock, "19:43");
    l.items = {
        title(N_("Appearance")),
        line(&img::home_shape_16x16, "Th\xC3\xA8me", "Ferrari", ui::Accessory::chevron),
        line(&img::preheat_white_16x16, "Luminosit\xC3\xA9 de l'\xC3\xA9" "cran", "80 %"),
        title(N_("Use")),
        line(&img::info_16x16, "Veille\nL'\xC3\xA9" "cran s'\xC3\xA9teint au bout de 10 min", nullptr, ui::Accessory::toggle_on),
        line(&img::speed_16x16, "Changement de page", "Rapide"),
    };
    l.items[5].row.edited = true;
    l.focus = 1;
    return l;
}

void list_page(ui::Canvas &c, const ExampleList &l) {
    c.background(ui::Ground::page);
    const int16_t pitch = layout::row_pitch(int(l.items.size()), layout::list.Height());
    const int shown = layout::list.Height() / pitch;
    ui::list(c, { .rect = layout::list, .pitch = pitch, .places = uint8_t(l.items.size()), .count = int(l.items.size()), .first = 0, .shown = shown, .item = ExampleList::item_at, .ctx = &l });
    ui::header(c, l.chrome);
    ui::tab_bar(c, l.chrome);
}

template <class Model>
std::function<banc::Draw()> drawing(void (*draw)(ui::Canvas &, const Model &), Model (*make)()) {
    return [=] {
        auto model = std::make_shared<Model>(make());
        return banc::Draw([=](ui::Canvas &c) { draw(c, *model); });
    };
}

// ---- Le choix du thème ----

/// Une case d'aperçu : la vignette décodée (vide : les couleurs du thème), comme ThemesView sur l'imprimante
struct Preview {
    Rect16 rect;
    std::vector<Color> px;
    Color screen, surface, accent;
    bool current = false;
    uint8_t center = theme_tile_w / 2;
};

struct Choice {
    ThemesModel model;
    std::vector<Preview> previews;
};

Color preview_point(const void *ctx, int x, int y, Color under) {
    const Preview &p = *static_cast<const Preview *>(ctx);
    const ThemesCrop crop(p.rect, p.center);
    const int sx = crop.x(x - p.rect.Left()), sy = crop.y(y - p.rect.Top());
    const bool in = sx >= 0 && sx < theme_tile_w && sy >= 0 && sy < theme_tile_h;
    const Color image = !p.px.empty() && in ? p.px[size_t(sy) * theme_tile_w + size_t(sx)] : ThemesMock(p.rect).at({ int16_t(x), int16_t(y) }, p.screen, p.surface, p.accent);
    // Coins arrondis comme ThemesView (radius_small), lissés sur ce qui est dessous
    constexpr int rad = style::radius_small;
    const int lx = x - p.rect.Left(), ly = y - p.rect.Top(), w = p.rect.Width(), h = p.rect.Height();
    const int cx = lx < rad ? lx : (lx >= w - rad ? w - 1 - lx : -1);
    const int cy = ly < rad ? ly : (ly >= h - rad ? h - 1 - ly : -1);
    return cx >= 0 && cy >= 0 ? spool::mix_quarters(image, under, spool::corner_beyond_quarters(cx, cy, rad)) : image;
}

void choice_page(ui::Canvas &c, const Choice &e) {
    draw_themes(c, e.model);
    for (const Preview &p : e.previews) {
        if (!c.touches(p.rect)) {
            continue;
        }
        c.pixels(p.rect, preview_point, &p);
        if (p.current) {
            const Rect16 k = themes_check(p.rect);
            c.round(k, style::pill(k.Height()), style::accent);
            c.icon(point_i16_t { int16_t(k.Left() + style::ring), int16_t(k.Top() + style::ring) }, img::ok_16x16,
                style::on_accent == style::text_strong ? ui::IconLook::plain : ui::IconLook::black);
        }
    }
    ui::header(c, e.model.chrome);
    ui::tab_bar(c, e.model.chrome);
}

std::vector<Color> tile_pixels(theme::Id id) {
    theme::Tile tile(id);
    std::vector<Color> px;
    if (!tile.ok()) {
        return px;
    }
    px.resize(size_t(theme_tile_w) * theme_tile_h);
    for (int y = 0; y < theme_tile_h; ++y) {
        for (int x = 0; x < theme_tile_w; ++x) {
            px[size_t(y) * theme_tile_w + size_t(x)] = tile.at(x, y);
        }
    }
    return px;
}

ui::Text name_of(theme::Id id) {
    const theme::Theme &t = theme::get(id);
    return t.translated ? ui::tr(t.name) : ui::raw(t.name);
}

/// Un thème (tuile de thème ou de catégorie qui le montre)
void add(Choice &e, ThemesModel::Tile tile, std::optional<theme::Id> id, Color screen = {}, Color surface = {}, Color accent = {}) {
    const uint8_t i = e.model.count++;
    Preview p { .rect = {}, .px = {}, .screen = screen, .surface = surface, .accent = accent, .current = tile.current && tile.kind == ThemesModel::Tile::Kind::theme };
    if (id) {
        const theme::Theme &t = theme::get(*id);
        p.px = tile_pixels(*id);
        p.screen = t.palette.screen;
        p.surface = t.palette.surface;
        p.accent = tile.accent = t.palette.accent;
        p.center = t.center;
    } else {
        tile.accent = accent; // un thème de la clé : son trait
    }
    e.model.tiles[i] = tile;
    e.previews.push_back(p);
}

void add_tool(Choice &e, const img::Resource *icon, ui::Text title, ui::Text subtitle) {
    e.model.tiles[e.model.count++] = { .kind = ThemesModel::Tile::Kind::tool, .icon = icon, .title = title, .subtitle = subtitle };
}

/// La place d'un titre, tel qu'il est montré (traduit), comme l'écran la compte
int16_t word_w(const ui::Text &t, bool whole) {
    std::array<char, 64> text {};
    if (t.kind() == ui::Text::Kind::msgid) {
        ui::translate(t.chars()).copyToRAM(text.data(), text.size());
        return themes_word_w(text.data(), whole);
    }
    return themes_word_w(t.chars() ? t.chars() : "", whole);
}

/// Les cases d'aperçu, une fois toutes les tuiles posées (la grille dépend de leur nombre)
Choice finish(Choice e, uint8_t focus) {
    e.model.word_w = 0;
    for (uint8_t i = 0; i < e.model.count; ++i) {
        if (e.model.tiles[i].icon && themes_narrow(themes_tile(i, e.model.count))) {
            e.model.word_w = std::max(e.model.word_w, word_w(e.model.tiles[i].title, false));
        } else if (e.model.tiles[i].kind != ThemesModel::Tile::Kind::tool) {
            const bool whole = e.model.tiles[i].kind == ThemesModel::Tile::Kind::category && themes_grid(e.model.count).cols == 2;
            e.model.word_w = std::max({ e.model.word_w, word_w(e.model.tiles[i].title, whole), word_w(e.model.tiles[i].subtitle, whole) });
        }
    }
    size_t k = 0;
    for (uint8_t i = 0; i < e.model.count; ++i) {
        if (e.model.tiles[i].kind != ThemesModel::Tile::Kind::tool) {
            e.previews[k++].rect = themes_preview(themes_tile(i, e.model.count), e.model.word_w);
        }
    }
    e.model.chrome.focus = focus;
    return e;
}

ui::Chrome choice_chrome(ui::Text title) {
    ui::Chrome ch { .title = title, .has_back = true, .nozzle = 24, .bed = 21, .chamber = 22, .network = &img::lan_16x16, .tab = 3 };
    set(ch.clock, "19:43");
    return ch;
}

/// « 7 thèmes »
ui::Text count_text(int n) {
    static std::array<std::array<char, 16>, 16> kept;
    StringViewUtf8Parameters<8> params;
    ui::translate(N_("%d themes")).formatted(params, n).copyToRAM(kept[n].data(), kept[n].size());
    return ui::raw(kept[n].data());
}

/// Les catégories : 5 des nôtres, importer, LED (7 tuiles, grille de 2 × 4)
/// mine : deux catégories à lui en plus (9 tuiles, 3 × 3 : importer et LED dans des cases étroites) ; driver : le nom de thème le
/// plus long est en place
Choice example_categories(bool mine, bool driver) {
    using K = ThemesModel::Tile::Kind;
    Choice e { .model = { .chrome = choice_chrome(ui::tr(N_("Theme"))) } };
    add(e, { .kind = K::category, .title = ui::tr(N_("Classic")), .subtitle = ui::tr(N_("1 theme")) }, std::nullopt, style::classic.screen, style::classic.surface, style::classic.accent);
    add(e, { .kind = K::category, .title = ui::tr(N_("Moods")), .subtitle = count_text(6) }, theme::Id::legend);
    add(e, { .kind = K::category, .title = ui::tr(N_("F1 teams")), .subtitle = driver ? count_text(12) : ui::raw("Ferrari"), .current = !driver }, theme::Id::ferrari);
    add(e, { .kind = K::category, .title = ui::tr(N_("F1 drivers")), .subtitle = driver ? ui::raw("Michael Schumacher") : count_text(7), .current = driver }, theme::Id::schumacher);
    add(e, { .kind = K::category, .title = ui::tr(N_("Team France")), .subtitle = count_text(2) }, theme::Id::france_football);
    if (mine) {
        add(e, { .kind = K::category, .title = ui::tr(N_("My themes")), .subtitle = count_text(3) }, std::nullopt, Color::from_raw(0x2A2233), Color::from_raw(0x3E3447), Color::from_raw(0xFFB38A)); // style: couleurs d'un thème personnel d'exemple
        add(e, { .kind = K::category, .title = ui::raw("Saisons"), .subtitle = count_text(4) }, std::nullopt, Color::from_raw(0x101A14), Color::from_raw(0x22302A), Color::from_raw(0x7CFC9A)); // style: couleurs d'un thème personnel d'exemple
    }
    add_tool(e, &img::transfer_icon_16x16, ui::tr(mine ? N_("Import") : N_("Import from USB")), mine ? ui::tr(N_("from USB")) : ui::raw("OD3D_THEMES"));
    e.model.tiles[e.model.count++] = { .kind = ThemesModel::Tile::Kind::tool, .title = mine ? ui::tr(N_("Theme LEDs")) : ui::tr(N_("Theme LEDs\nThe bar below the screen takes its colors")), .accessory = ui::Accessory::toggle_on };
    return finish(std::move(e), 2);
}

/// Les thèmes d'une catégorie (12 écuries : 3 × 4 ; 7 pilotes : 2 × 4 ; 6 ambiances : 3 × 2 ; 2 équipes : rangées)
Choice example_list(const char *title, theme::Category category, theme::Id current) {
    Choice e { .model = { .chrome = choice_chrome(ui::tr(title)) } };
    std::array<theme::Id, size_t(theme::Id::count)> ids;
    const size_t n = theme::in_category(category, ids);
    uint8_t focus = 0;
    for (size_t i = 0; i < n && i < ThemesModel::max_tiles; ++i) {
        focus = ids[i] == current ? uint8_t(i) : focus;
        add(e, { .kind = ThemesModel::Tile::Kind::theme, .title = name_of(ids[i]), .current = ids[i] == current }, ids[i]);
    }
    return finish(std::move(e), uint8_t(focus + 1 < n ? focus + 1 : 0));
}

/// Importer depuis la clé : 4 fichiers (un refusé, un importé à l'instant), puis « Tout importer » (5 tuiles) ; fifth : un de plus,
/// « Tout importer » dans une case étroite
Choice example_import(bool fifth) {
    using K = ThemesModel::Tile::Kind;
    Choice e { .model = { .chrome = choice_chrome(ui::tr(N_("Import from USB"))) } };
    add(e, { .kind = K::theme, .title = ui::raw("Aube") }, std::nullopt, Color::from_raw(0x2A2233), Color::from_raw(0x3E3447), Color::from_raw(0xFFB38A)); // style: couleurs d'un thème personnel d'exemple
    add(e, { .kind = K::theme, .title = ui::raw("Circuit"), .current = true }, std::nullopt, Color::from_raw(0x101A14), Color::from_raw(0x22302A), Color::from_raw(0x7CFC9A)); // style: couleurs d'un thème personnel d'exemple
    add(e, { .kind = K::theme, .title = ui::raw("ancien.od3t"), .dimmed = true }, std::nullopt, Color::from_raw(0x1B1C1E), Color::from_raw(0x26282B), Color::from_raw(0x6B6F75)); // style: couleurs d'un fichier refusé
    add(e, { .kind = K::theme, .title = ui::raw("Mon atelier") }, std::nullopt, Color::from_raw(0x1E1A14), Color::from_raw(0x332C22), Color::from_raw(0xF2C14E)); // style: couleurs d'un thème personnel d'exemple
    if (fifth) {
        add(e, { .kind = K::theme, .title = ui::raw("Vagues") }, std::nullopt, Color::from_raw(0x0E1A24), Color::from_raw(0x223240), Color::from_raw(0x6FC8E8)); // style: couleurs d'un thème personnel d'exemple
    }
    add_tool(e, &img::transfer_icon_16x16, ui::tr(N_("Import all")), fifth ? ui::tr(N_("from USB")) : ui::raw("OD3D_THEMES"));
    return finish(std::move(e), 4);
}

/// Les cases d'aperçu comme des fenêtres directes prêtes : jusqu'à 12 trous du flux (vérification 8)
std::vector<Rect16> thumbs(const Choice &e) {
    std::vector<Rect16> out;
    for (const Preview &p : e.previews) {
        out.push_back(p.rect);
    }
    return out;
}

} // namespace

TEST_CASE("od3d banc: theme choice (T109)") {
    banc::use_theme(theme::Id::classic); // les vignettes se lisent dans tiles.art
    const Choice categories = example_categories(false, false);
    banc::page("themes-categories", choice_page, categories, thumbs(categories));
    const Choice driver = example_categories(false, true);
    banc::page("themes-categories-pilote", choice_page, driver, thumbs(driver));
    const Choice mine = example_categories(true, true);
    banc::page("themes-categories-a-lui", choice_page, mine, thumbs(mine));
    const Choice teams = example_list(N_("F1 teams"), theme::Category::teams, theme::Id::ferrari);
    banc::page("themes-ecuries", choice_page, teams, thumbs(teams));
    const Choice drivers = example_list(N_("F1 drivers"), theme::Category::drivers, theme::Id::schumacher);
    banc::page("themes-pilotes", choice_page, drivers, thumbs(drivers));
    const Choice moods = example_list(N_("Moods"), theme::Category::moods, theme::Id::legend);
    banc::page("themes-ambiances", choice_page, moods, thumbs(moods));
    const Choice france = example_list(N_("Team France"), theme::Category::france, theme::Id::france_rugby);
    banc::page("themes-france", choice_page, france, thumbs(france));
    const Choice import = example_import(false);
    banc::page("themes-importer", choice_page, import, thumbs(import));
    const Choice import6 = example_import(true);
    banc::page("themes-importer-6", choice_page, import6, thumbs(import6));
}

TEST_CASE("od3d banc: every theme, home and a list (T109)") {
    for (size_t i = 0; i < size_t(theme::Id::count); ++i) {
        const theme::Id id = theme::Id(i);
        banc::page_in(id, "theme-accueil", drawing(home_page, example_mmu));
        banc::page_in(id, "theme-accueil-indx-8", drawing(home_page, example_indx8));
        banc::page_in(id, "theme-accueil-large", drawing(home_page, example_single));
        banc::page_in(id, "theme-liste", drawing(list_page, display_list));
    }
}
