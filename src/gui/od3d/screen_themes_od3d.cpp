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
#include <feature/od3d/store_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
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

    // Tuiles qui remplissent la page (retour du 08/12 au soir : petites, beaucoup de vide) : leur grille dépend de leur
    // nombre. Catégories sur 2 colonnes ; thèmes : 2 en lignes pleine largeur, puis 2 × 2, 3 × 2, 3 × 3, 3 × 4
    constexpr int16_t gap = 8;
    constexpr int16_t area_w = style::screen_w - 2 * style::margin;
    constexpr int16_t area_top = style::top, area_bottom = style::content.Bottom() - style::ring; ///< corps : 46 à 272

    struct Grid {
        uint8_t cols, rows;
    };
    constexpr Grid grid_for(size_t n) {
        return n <= 2 ? Grid { 1, 2 } : n <= 4 ? Grid { 2, 2 } : n <= 6 ? Grid { 3, 2 } : n <= 9 ? Grid { 3, 3 } : Grid { 3, 4 };
    }

    /// Corps de la tuile i dans la grille ; seule sur sa rangée, la dernière prend toute la largeur
    constexpr Rect16 cell(size_t i, size_t n, Grid g) {
        const int16_t w = (area_w - (g.cols - 1) * gap) / g.cols;
        const int16_t h = (area_bottom + 1 - area_top - (g.rows - 1) * gap) / g.rows;
        const int16_t x = style::margin + int16_t(i % g.cols) * (w + gap), y = area_top + int16_t(i / g.cols) * (h + gap);
        return i + 1 == n && i % g.cols == 0 ? Rect16(x, y, area_w, h) : Rect16(x, y, w, h);
    }
    constexpr Grid category_grid { 2, 3 };

    constexpr bool cells_fit() {
        for (size_t n = 1; n <= 12; ++n) {
            for (size_t i = 0; i < n; ++i) {
                if (!style::inside(style::content, style::with_ring(cell(i, n, grid_for(n)))) || cell(i, n, grid_for(n)).Height() < 48) {
                    return false;
                }
            }
        }
        return style::inside(style::content, style::with_ring(cell(size_t(theme::Category::count) - 1, size_t(theme::Category::count), category_grid)));
    }
    static_assert(cells_fit(), "les tuiles restent sous l'en-tête, au-dessus des onglets, assez hautes pour le doigt");
    static_assert(size_t(theme::Category::count) <= 6);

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

    /// Aperçu w × h d'un thème : sa vignette (tiles.art) recadrée au milieu, ou ses couleurs sans illustration (le fond,
    /// une carte, l'accent)
    void draw_preview(Rect16 r, theme::Id id) {
        if (noted(r)) {
            return;
        }
        const theme::Theme &t = theme::get(id);
        theme::Tile tile(id);
        const int dx = std::max(0, (theme::tile_w - r.Width()) / 2), dy = std::max(0, (theme::tile_h - r.Height()) / 2);
        draw_pixels(r, [&](int x, int y) {
            if (tile.ok() && x < theme::tile_w && y < theme::tile_h) {
                return tile.at(dx + x, dy + y);
            }
            const style::Palette &p = t.palette;
            const bool card = x >= 6 && x < r.Width() - 6 && y >= 7 && y < r.Height() - 7;
            const bool accent = card && y >= r.Height() - 12 && x < r.Width() / 2;
            return accent ? p.accent : card ? p.surface
                                            : p.screen;
        });
    }

    /// Repère du thème actif : coche sur une pastille de l'accent, en haut à droite de l'aperçu
    void draw_check(Rect16 preview) {
        const int16_t inset = int16_t(std::clamp((preview.Height() - 22) / 2, 0, 4)); // dans un bandeau bas aussi
        const Rect16 pill(preview.Right() + 1 - 22 - inset, preview.Top() + inset, 22, 22);
        const Rect16 glyph(pill.Left() + 3, pill.Top() + 3, 16, 16);
        draw_rounded_frame(pill, style::accent, style::accent, style::accent, style::radius_small, 0, std::span<const Rect16>(&glyph, 1));
        draw_icon({ glyph.Left(), glyph.Top() }, img::ok_16x16, style::accent, ropfn { .swap_bw = style::on_accent == COLOR_BLACK ? has_swapped_bw::yes : has_swapped_bw::no });
    }

    /// Thème montré par la tuile d'une catégorie : l'actuel s'il en fait partie, sinon le premier
    theme::Id showcase(theme::Category category) {
        std::array<theme::Id, size_t(theme::Id::count)> ids;
        const size_t n = theme::in_category(category, ids);
        return theme::get(current()).category == category ? current() : n ? ids[0] : theme::Id::classic;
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
    // L'aperçu du thème qu'on y trouve (l'actuel s'il en fait partie) en bandeau, puis icône et nom, puis le thème actuel
    // (de l'accent) ou le nombre de thèmes. Pleine largeur (la dernière seule sur sa rangée) : l'aperçu à gauche, à la
    // largeur d'une vignette, le texte à droite
    const bool wide = body.Width() > 2 * theme::tile_w;
    const Rect16 preview = wide ? Rect16(body.Left() + 4, body.Top() + 4, theme::tile_w, body.Height() - 8)
                                : Rect16(body.Left() + 4, body.Top() + 4, body.Width() - 8, body.Height() - 4 - 3 - height(Font::normal) - height(Font::small) - 2);
    draw_preview(preview, showcase(category));
    const int16_t left = wide ? preview.Right() + 1 + 10 : body.Left() + 6;
    const int16_t title_y = wide ? body.Top() + (body.Height() - height(Font::normal) - height(Font::small)) / 2 : preview.Bottom() + 1 + 3;
    draw_icon({ left, int16_t(title_y + (height(Font::normal) - info.icon->h) / 2) }, *info.icon, fill());
    const int16_t x = left + 16 + 6;
    const uint16_t w = body.Right() + 1 - x - 6;
    const string_view_utf8 title = _(info.name);
    const Font title_font = title.computeNumUtf8Chars() * width(Font::normal) <= w ? Font::normal : Font::small;
    draw_text(Rect16(x, title_y, w, height(Font::normal)), title, title_font, style::text_strong, fill());
    std::array<theme::Id, size_t(theme::Id::count)> ids;
    const size_t n = theme::in_category(category, ids);
    const theme::Id now = current();
    const bool here = theme::get(now).category == category;
    StringViewUtf8Parameters<8> params;
    const string_view_utf8 sub = here ? theme_name(now) : (n == 1 ? _("1 theme") : _("%d themes").formatted(params, int(n)));
    draw_text(layout::clear_of_corners(body, radius, Rect16(x, title_y + height(Font::normal), w, height(Font::small))), sub, Font::small, here ? style::accent : style::text_muted, fill());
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
    const bool now = id == current();
    const Color name_color = now ? style::accent : style::text_strong; // le thème actuel : son nom de l'accent
    if (body.Width() > 2 * theme::tile_w) {
        // Tuile pleine largeur (2 thèmes) : la vignette à gauche, le nom en gras et un trait de l'accent à droite
        const Rect16 image(body.Left() + 4, body.Top() + std::max(4, (body.Height() - theme::tile_h) / 2), theme::tile_w, std::min<int>(theme::tile_h, body.Height() - 8));
        draw_preview(image, id);
        if (now) {
            draw_check(image);
        }
        const int16_t x = image.Right() + 1 + 14;
        const uint16_t w = body.Right() + 1 - x - 8;
        const int16_t y = body.Top() + (body.Height() - height(Font::normal) - 6 - 4) / 2;
        draw_text(Rect16(x, y, w, height(Font::normal)), theme_name(id), Font::normal, name_color, fill());
        draw_rounded_frame(Rect16(x, y + height(Font::normal) + 6, 64, 4), fill(), theme::get(id).palette.accent, theme::get(id).palette.accent, 2, 0);
        return;
    }
    // Grille : la vignette, un trait de l'accent dessous, le nom (les noms de pilotes ne tenaient pas à côté)
    const Rect16 image(body.Left() + 4, body.Top() + 4, body.Width() - 8, body.Height() - 4 - 3 - 2 - height(Font::small) - 2);
    draw_preview(image, id);
    if (now) {
        draw_check(image);
    }
    const Rect16 bar(image.Left(), image.Bottom() + 1, image.Width(), 3);
    draw_rounded_frame(bar, fill(), theme::get(id).palette.accent, theme::get(id).palette.accent, 0, 0);
    draw_name(Rect16(image.Left(), bar.Bottom() + 1 + 2, image.Width(), height(Font::small)), theme_name(id), name_color, fill());
}

void ThemeTile::unconditionalDraw() {
    // Le thème actuel : un contour de l'accent, en plus de sa coche et de son nom
    if (!HasValidBackground() && id == current()) {
        draw_card(style::accent, 2);
        return;
    }
    Card::unconditionalDraw();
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
    , tiles { ThemeCategoryTile(this, cell(I, size_t(theme::Category::count), category_grid), theme::Category(I))... }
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
    /// Place de la tuile i : la grille selon le nombre de thèmes de la catégorie (une tuile cachée : à la place de la 1re)
    Rect16 list_cell(size_t i) {
        std::array<theme::Id, size_t(theme::Id::count)> ids;
        const size_t n = std::max<size_t>(1, theme::in_category(chosen, ids));
        return cell(i < n ? i : 0, n, grid_for(n));
    }
} // namespace

template <size_t... I>
ScreenThemeList::ScreenThemeList(std::index_sequence<I...>)
    : Screen(true)
    , header(this, _(categories[size_t(chosen)].name), true)
    , tiles { ThemeTile(this, list_cell(I), list_id(I))... }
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
