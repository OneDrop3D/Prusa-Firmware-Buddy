/// @file
#include "screen_themes_od3d.hpp"

#include "layout_od3d.hpp"
#include "menu_items_od3d.hpp"
#include "screen_files_od3d.hpp"
#include "thumbnail_od3d.hpp"

#include <ScreenHandler.hpp>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <display.hpp>
#include <fcntl.h>
#include <feature/od3d/store_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <unistd.h>
#include <utils/string_builder.hpp>

namespace od3d {

namespace {

    struct CategoryInfo {
        theme::Category category;
        const char *name;
        const img::Resource *icon;
    };
    constexpr CategoryInfo categories[] = {
#define OD3D_THEME_CATEGORY_TABLE
#include "theme_table_od3d.inc"
#undef OD3D_THEME_CATEGORY_TABLE
    };
    static_assert(std::size(categories) == size_t(theme::Category::count));

    /// Catégorie de la dernière tuile touchée : ScreenThemeList la montre
    theme::Category chosen = theme::Category::classic;

    // Tuiles de la taille de « Fichiers » de l'accueil (48 px de haut), 3 par rangée sur toute la largeur, 4 rangées
    constexpr uint16_t tile_w = 148, tile_h = 48;
    constexpr int16_t gap_x = 10, gap_y = 8;
    constexpr Rect16 tile_body(size_t i) {
        return Rect16(int16_t(style::margin + (i % 3) * (tile_w + gap_x)), int16_t(style::top + (i / 3) * (tile_h + gap_y)), tile_w, tile_h);
    }
    static_assert(tile_body(2).Right() == style::screen_w - 1 - style::margin, "3 tuiles sur toute la largeur");
    static_assert(style::inside(style::content, style::with_ring(tile_body(11))), "4 rangées sous l'en-tête, au-dessus des onglets");

    theme::Id current() {
        return theme::from_stored(od3d_store().od3d_theme.get());
    }

    string_view_utf8 theme_name(theme::Id id) {
        const theme::Theme &t = theme::get(id);
        return t.translated ? _(t.name) : string_view_utf8::MakeCPUFLASH(t.name);
    }

    /// Une ligne de petit texte ; trop long, le prénom devient son initiale (« M. Schumacher »)
    void draw_name(Rect16 line, const string_view_utf8 &name, Color fg, Color bg) {
        std::array<char, 48> text;
        StringBuilder(text).append_string_view(name);
        const size_t fits = line.Width() / width(Font::small);
        if (name.computeNumUtf8Chars() > fits) {
            if (char *space = strchr(text.data(), ' '); space && space > text.data() + 1) {
                text[1] = '.';
                memmove(text.data() + 2, space, strlen(space) + 1); // « M » « . » puis « Schumacher »
            }
        }
        // Le reste de la carte autour de la ligne : peint par son cadre (draw_card), comme tout contenu de carte
        draw_text(line, string_view_utf8::MakeRAM(text.data()), Font::small, fg, bg, Align_t::Center());
    }

    /// Aperçu w × h de l'illustration d'un thème (une ligne de l'illustration sur 320 / h, une colonne sur 480 / w), ou
    /// de ses couleurs sans illustration : le fond, une carte, l'accent
    void draw_preview(Rect16 r, const theme::Theme &t) {
        if (noted(r)) {
            return;
        }
        std::array<uint8_t, 60> head {};
        std::array<uint8_t, style::screen_w / 2> row;
        int fd = -1;
        if (t.art) {
            char path[96];
            snprintf(path, sizeof path, "%s/%s.art", theme::art_dir, t.art);
            fd = ::open(path, O_RDONLY);
            if (fd >= 0 && (::read(fd, head.data(), head.size()) != ssize_t(head.size()) || memcmp(head.data(), "OD3A", 4) != 0)) {
                ::close(fd);
                fd = -1;
            }
        }
        const style::Palette &p = t.palette;
        int loaded = -1;
        draw_pixels(r, [&](int x, int y) {
            if (fd < 0) { // sans illustration : le fond, une carte au milieu, un trait d'accent
                const bool card = x >= 6 && x < r.Width() - 6 && y >= 7 && y < r.Height() - 7;
                const bool accent = card && y >= r.Height() - 12 && x < r.Width() / 2;
                return accent ? p.accent : card ? p.surface
                                                : p.screen;
            }
            // Un bandeau de la scène (case d'aperçu de l'accueil), à l'échelle de sa largeur, sur le sujet de l'illustration
            const int sy = std::min<int>(theme::scene.Top() + t.band + y * theme::scene.Width() / r.Width(), theme::scene.Bottom());
            if (sy != loaded) {
                loaded = sy;
                if (::lseek(fd, off_t(60 + sy * row.size()), SEEK_SET) < 0 || ::read(fd, row.data(), row.size()) != ssize_t(row.size())) {
                    row.fill(0);
                }
            }
            const int sx = theme::scene.Left() + x * theme::scene.Width() / r.Width();
            const uint8_t b = row[sx >> 1];
            const uint8_t i = (sx & 1) ? (b & 0x0F) : (b >> 4);
            return Color::from_rgb(head[12 + 3 * i], head[13 + 3 * i], head[14 + 3 * i]);
        });
        if (fd >= 0) {
            ::close(fd);
        }
    }

} // namespace

void apply_theme(theme::Id id) {
    od3d_store().od3d_theme.set(uint8_t(id));
    theme::apply(id);
    chrome::forget_all(); // ce qui est à l'écran est dans l'ancien thème
    forget_file_infos(); // vignettes gardées en mémoire : avec le fond de l'ancien thème
    // L'écran ouvert se reconstruit à sa place : Close + Open du même écran écrasait l'écran d'en dessous dans la pile
    // (« Screen stack underflow », 08/12)
    Screens::Access()->recreate_current();
}

// ---- Tuile de catégorie ----

ThemeCategoryTile::ThemeCategoryTile(window_t *parent, Rect16 body, theme::Category category)
    : Card(parent, style::with_ring(body), nullptr)
    , category(category) {}

void ThemeCategoryTile::draw_content(Rect16 body) {
    const CategoryInfo &info = categories[size_t(category)];
    // Comme IconCard (« Fichiers ») : tuile de 22 px, titre, sous-titre
    const Rect16 t(body.Left() + 7, body.Top() + (body.Height() - 22) / 2, 22, 22);
    const Rect16 glyph(t.Left() + 3, t.Top() + (22 - info.icon->h) / 2, 16, info.icon->h);
    draw_rounded_frame(t, fill(), style::tile, style::tile, style::radius_small, 0, std::span<const Rect16>(&glyph, 1));
    draw_icon({ glyph.Left(), glyph.Top() }, *info.icon, style::tile);
    const int16_t x = t.Right() + 1 + 6;
    const uint16_t w = body.Right() + 1 - x - 4;
    const string_view_utf8 title = _(info.name);
    const Font title_font = title.computeNumUtf8Chars() * width(Font::normal) <= w ? Font::normal : Font::small;
    draw_text(layout::clear_of_corners(body, radius, Rect16(x, body.Top() + 7, w, height(Font::normal))), title, title_font, style::text_strong, fill());
    std::array<theme::Id, size_t(theme::Id::count)> ids;
    const size_t n = theme::in_category(category, ids);
    const theme::Id now = current();
    StringViewUtf8Parameters<8> params;
    const string_view_utf8 sub = theme::get(now).category == category ? theme_name(now) : (n == 1 ? _("1 theme") : _("%d themes").formatted(params, int(n)));
    draw_text(layout::clear_of_corners(body, radius, Rect16(x, body.Top() + 27, w, height(Font::small))), sub, Font::small,
        theme::get(now).category == category ? style::accent : style::text_muted, fill());
}

void ThemeCategoryTile::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if ((event == GUI_event_t::CLICK || event == GUI_event_t::TOUCH_CLICK) && IsEnabled()) {
        chosen = category;
        open_screen<ScreenThemeList>();
        return;
    }
    Card::windowEvent(sender, event, param);
}

// ---- Tuile de thème ----

ThemeTile::ThemeTile(window_t *parent, Rect16 body, theme::Id id)
    : Card(parent, style::with_ring(body), nullptr)
    , id(id) {}

void ThemeTile::draw_content(Rect16 body) {
    const theme::Theme &t = theme::get(id);
    // Bandeau de la scène en haut, nom dessous (les noms de pilotes ne tenaient pas à côté d'un aperçu)
    const Rect16 preview(body.Left() + 4, body.Top() + 4, body.Width() - 8, 24);
    draw_preview(preview, t);
    const Rect16 line(body.Left() + 4, preview.Bottom() + 2, body.Width() - 8, height(Font::small));
    // Le thème actuel : son nom de la couleur de l'accent
    draw_name(line, theme_name(id), id == current() ? style::accent : style::text_strong, fill());
}

void ThemeTile::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if ((event == GUI_event_t::CLICK || event == GUI_event_t::TOUCH_CLICK) && IsEnabled()) {
        if (id != current()) {
            apply_theme(id);
        }
        return;
    }
    Card::windowEvent(sender, event, param);
}

// ---- Écrans ----

ScreenThemeCategories::ScreenThemeCategories()
    : ScreenThemeCategories(std::make_index_sequence<size_t(theme::Category::count)>()) {}

template <size_t... I>
ScreenThemeCategories::ScreenThemeCategories(std::index_sequence<I...>)
    : Screen(true)
    , header(this, _("Theme"), true)
    , tiles { ThemeCategoryTile(this, tile_body(I), theme::Category(I))... }
    , tabs(this, TabBar::Tab::settings) {
    // La catégorie du thème actuel en premier sous la molette
    tiles[size_t(theme::get(current()).category)].SetFocus();
}

ScreenThemeList::ScreenThemeList()
    : ScreenThemeList(std::make_index_sequence<max_tiles>()) {}

namespace {
    std::array<theme::Id, size_t(theme::Id::count)> list_ids;
    size_t list_count = 0;
    theme::Id list_id(size_t i) {
        if (i == 0) {
            list_count = theme::in_category(chosen, list_ids);
        }
        return i < list_count ? list_ids[i] : theme::Id::classic;
    }
} // namespace

template <size_t... I>
ScreenThemeList::ScreenThemeList(std::index_sequence<I...>)
    : Screen(true)
    , header(this, _(categories[size_t(chosen)].name), true)
    , tiles { ThemeTile(this, tile_body(I), list_id(I))... }
    , tabs(this, TabBar::Tab::settings) {
    static_assert(max_tiles == 12);
    for (size_t i = 0; i < tiles.size(); ++i) {
        const bool used = i < list_count;
        tiles[i].set_visible(used);
        tiles[i].set_enabled(used);
        if (used && list_ids[i] == current()) {
            tiles[i].SetFocus();
        }
    }
}

// ---- Élément de menu ----

MI_THEME::MI_THEME()
    : IWindowMenuItem(_("Theme"), nullptr, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_THEME::click(IWindowMenu &) {
    open_screen<ScreenThemeCategories>();
}

} // namespace od3d
