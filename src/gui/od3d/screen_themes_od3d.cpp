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
#include <dirent.h>
#include <display.hpp>
#include <feature/od3d/store_od3d.hpp>
#include <feature/od3d/theme_leds_od3d.hpp>
#include <feature/od3d/ui_sounds_od3d.hpp>
#include <fcntl.h>
#include <i18n.h>
#include <img_resources.hpp>
#include <option/has_leds.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utils/string_builder.hpp>
#include <window_msgbox.hpp>

namespace od3d {

namespace {

    namespace tp = theme_perso;
    using Kind = ThemeTileInfo::Kind;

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

    // Tuiles qui remplissent la page (retour du 08/12 au soir : petites, beaucoup de vide) : leur grille dépend de leur
    // nombre. 2 en lignes pleine largeur, puis 2 × 2, 3 × 2, 3 × 3, 3 × 4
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

    constexpr bool cells_fit() {
        for (size_t n = 1; n <= 12; ++n) {
            for (size_t i = 0; i < n; ++i) {
                if (!style::inside(style::content, style::with_ring(cell(i, n, grid_for(n)))) || cell(i, n, grid_for(n)).Height() < 48) {
                    return false;
                }
            }
        }
        return true;
    }
    static_assert(cells_fit(), "les tuiles restent sous l'en-tête, au-dessus des onglets, assez hautes pour le doigt");
    static_assert(size_t(theme::Category::count) + tp::category_tiles + 2 <= ScreenThemeCategories::max_tiles);

    // ---- Thème en place ----

    uint8_t stored() {
        return od3d_store().od3d_theme.get();
    }

    std::optional<uint8_t> current_slot() {
        const uint8_t v = stored();
        return v >= tp::stored_base && v < tp::stored_base + tp::slots ? std::optional<uint8_t>(v - tp::stored_base) : std::nullopt;
    }

    theme::Id current_builtin() {
        return current_slot() ? theme::Id::count : theme::from_stored(stored());
    }

    /// Les sons et la couleur des LED du thème en place (le thème personnel peut avoir les siens)
    void set_extras(const tp::Sounds *sounds, std::optional<Color> led) {
        if (sounds) {
            ui_sounds::set_theme_sounds(sounds->notes, sounds->at);
        } else {
            ui_sounds::set_theme_sounds({}, {});
        }
        const Color c = led.value_or(style::accent);
        theme_leds::color = uint32_t(c.r) << 16 | uint32_t(c.g) << 8 | c.b;
    }

    /// Le thème personnel slot mis en place, sans rien enregistrer ; false : absent ou abîmé
    bool put_perso(uint8_t slot) {
        theme::External t;
        tp::Sounds sounds;
        std::optional<Color> led;
        if (!tp::load(slot, t, &sounds, &led)) {
            return false;
        }
        theme::apply(t);
        set_extras(&sounds, led);
        return true;
    }

    void put_builtin(theme::Id id) {
        theme::apply(id);
        set_extras(nullptr, std::nullopt);
    }

    void rebuild_screen() {
        chrome::forget_all(); // ce qui est à l'écran est dans l'ancien thème
        forget_file_infos(); // vignettes gardées en mémoire : avec le fond de l'ancien thème
        // L'écran ouvert se reconstruit à sa place : Close + Open du même écran écrasait l'écran d'en dessous dans la pile
        // (« Screen stack underflow », 08/12)
        Screens::Access()->recreate_current();
    }

    // ---- Catégories ----

    /// Catégories personnelles montrées (la dernière touchée est ouverte par ScreenThemeList)
    struct PersoCategories {
        std::array<std::array<char, tp::category_size>, tp::category_tiles> names {};
        uint8_t n = 0;
        bool overflow = false; ///< plus de catégories que de tuiles : les autres vont dans « Mes thèmes » (nom vide)
    };
    PersoCategories perso_categories;

    /// Tuile choisie : une des nôtres, une personnelle (son nom), ou l'importation
    struct Chosen {
        Kind kind = Kind::builtin;
        theme::Category category = theme::Category::classic;
        std::array<char, tp::category_size> name {};
    };
    Chosen chosen;

    /// La tuile de catégorie (indice dans perso_categories) où va un thème de catégorie category
    size_t perso_tile_of(const char *category) {
        size_t mine = tp::category_tiles;
        for (size_t i = 0; i < perso_categories.n; ++i) {
            if (strcmp(perso_categories.names[i].data(), category) == 0) {
                return i;
            }
            if (!perso_categories.names[i][0]) {
                mine = i;
            }
        }
        return mine; // « Mes thèmes », s'il est montré
    }

    /// Les catégories des thèmes rangés, dans l'ordre des emplacements ; « Mes thèmes » (vide) en plus s'il en manque
    void scan_perso_categories() {
        perso_categories = {};
        tp::Header h;
        for (uint8_t s = 0; s < tp::slots; ++s) {
            if (!tp::read_slot(s, h) || perso_tile_of(h.category.data()) < perso_categories.n) {
                continue;
            }
            if (perso_categories.n < tp::category_tiles) {
                perso_categories.names[perso_categories.n++] = h.category;
            } else {
                perso_categories.overflow = true;
            }
        }
        if (perso_categories.overflow && perso_tile_of("") == tp::category_tiles) {
            perso_categories.names[tp::category_tiles - 1] = {}; // la dernière devient « Mes thèmes »
        }
    }

    ThemeTileInfo info_of(uint8_t slot, const tp::Header &h) {
        ThemeTileInfo info;
        info.kind = Kind::perso;
        info.slot = slot;
        info.name = h.name;
        info.accent = h.colors[tp::accent];
        info.surface = h.colors[tp::surface];
        info.screen = h.colors[tp::page_top];
        info.tile_at = h.tile.at;
        info.tile_size = h.tile.size;
        info.current = current_slot() == slot;
        return info;
    }

    ThemeTileInfo info_of(theme::Id id) {
        const theme::Theme &t = theme::get(id);
        ThemeTileInfo info;
        info.kind = Kind::builtin;
        info.id = id;
        info.category = t.category;
        info.accent = t.palette.accent;
        info.surface = t.palette.surface;
        info.screen = t.palette.screen;
        info.current = current_builtin() == id;
        return info;
    }

    /// Tuiles du choix des catégories : les nôtres, les personnelles, importer, LED
    struct CategoryPlan {
        std::array<ThemeTileInfo, ScreenThemeCategories::max_tiles> tiles;
        size_t n = 0;
    };
    CategoryPlan category_plan;

    void plan_categories() {
        CategoryPlan &p = category_plan;
        p.n = 0;
        for (size_t c = 0; c < size_t(theme::Category::count); ++c) {
            std::array<theme::Id, size_t(theme::Id::count)> ids;
            const size_t n = theme::in_category(theme::Category(c), ids);
            const theme::Id now = current_builtin();
            const bool here = now != theme::Id::count && theme::get(now).category == theme::Category(c);
            ThemeTileInfo &t = p.tiles[p.n++];
            t = info_of(here ? now : n ? ids[0] : theme::Id::classic);
            t.category = theme::Category(c);
            t.count = uint8_t(n);
            t.current = here;
        }
        scan_perso_categories();
        const size_t first = p.n;
        for (size_t i = 0; i < perso_categories.n; ++i) {
            ThemeTileInfo &t = p.tiles[p.n++];
            t = {};
            t.kind = Kind::perso;
            memcpy(t.name.data(), perso_categories.names[i].data(), tp::category_size);
        }
        tp::Header h;
        for (uint8_t s = 0; s < tp::slots; ++s) {
            if (!tp::read_slot(s, h)) {
                continue;
            }
            const size_t i = perso_tile_of(h.category.data());
            if (i >= perso_categories.n) {
                continue;
            }
            ThemeTileInfo &t = p.tiles[first + i];
            const bool now = current_slot() == s, was_current = t.current;
            const uint8_t count = t.count;
            if (!count || now) { // le thème montré : celui en place, sinon le premier
                const auto name = t.name;
                t = info_of(s, h);
                t.name = name;
            }
            t.count = uint8_t(count + 1);
            t.current = was_current || now;
        }
        p.tiles[p.n++] = ThemeTileInfo { .kind = Kind::import };
#if HAS_LEDS()
        p.tiles[p.n++] = ThemeTileInfo { .kind = Kind::leds };
#endif
    }

    Rect16 category_cell(size_t i) {
        if (i == 0) {
            plan_categories();
        }
        return cell(i < category_plan.n ? i : 0, category_plan.n, grid_for(category_plan.n));
    }

    const ThemeTileInfo &category_info(size_t i) {
        return category_plan.tiles[std::min(i, category_plan.tiles.size() - 1)];
    }

    // ---- Thèmes d'une catégorie, ou fichiers de la clé ----

    struct ListPlan {
        std::array<ThemeTileInfo, 12> tiles;
        size_t n = 0;
    };
    ListPlan list_plan;

    bool ends_with_od3t(const char *name) {
        const size_t n = strlen(name);
        return n > 5 && strcasecmp(name + n - 5, ".od3t") == 0;
    }

    /// Fichiers *.od3t du dossier OD3D_THEMES de la clé, en-tête lu (11 au plus, puis « Tout importer »)
    void plan_files() {
        ListPlan &p = list_plan;
        p.n = 0;
        DIR *d = opendir(tp::usb_dir);
        if (!d) {
            return;
        }
        while (dirent *e = readdir(d)) {
            const char *shown = e->lfn ? e->lfn : e->d_name;
            if (p.n + 1 >= p.tiles.size() || !ends_with_od3t(shown) || strlen(e->d_name) >= ThemeTileInfo {}.file.size()) {
                continue;
            }
            ThemeTileInfo &t = p.tiles[p.n++];
            t = {};
            t.kind = Kind::file;
            strlcpy(t.file.data(), e->d_name, t.file.size()); // nom court : toujours ouvrable
            strlcpy(t.name.data(), shown, t.name.size()); // montré tant que l'en-tête n'est pas lu
            char path[96];
            snprintf(path, sizeof path, "%s/%s", tp::usb_dir, e->d_name);
            struct stat st;
            std::array<uint8_t, tp::header_size> head;
            const int fd = ::open(path, O_RDONLY);
            tp::Header h;
            theme::External ext;
            t.error = fd >= 0 && stat(path, &st) == 0 && ::read(fd, head.data(), head.size()) == ssize_t(head.size())
                ? tp::parse_header(head, uint32_t(std::min<off_t>(st.st_size, UINT32_MAX / 2)), h)
                : tp::Error::read;
            if (fd >= 0) {
                ::close(fd);
            }
            if (t.error == tp::Error::ok) {
                t.error = tp::make_theme(h, ext);
                t.accent = h.colors[tp::accent];
                t.surface = h.colors[tp::surface];
                t.screen = h.colors[tp::page_top];
                memcpy(t.category_name.data(), h.category.data(), tp::category_size);
                t.name = h.name;
            }
        }
        closedir(d);
        if (p.n) {
            p.tiles[p.n++] = ThemeTileInfo { .kind = Kind::import }; // « Tout importer »
        }
    }

    void plan_list() {
        ListPlan &p = list_plan;
        p.n = 0;
        if (chosen.kind == Kind::import) {
            plan_files();
            return;
        }
        if (chosen.kind == Kind::builtin) {
            std::array<theme::Id, size_t(theme::Id::count)> ids;
            const size_t n = theme::in_category(chosen.category, ids);
            for (size_t i = 0; i < n && p.n < p.tiles.size(); ++i) {
                p.tiles[p.n++] = info_of(ids[i]);
            }
            return;
        }
        // Une catégorie personnelle : les thèmes qui y vont (12 au plus : THEME_PERSO.md, limites)
        const size_t mine = perso_tile_of(chosen.name.data());
        tp::Header h;
        for (uint8_t s = 0; s < tp::slots && p.n < p.tiles.size(); ++s) {
            if (tp::read_slot(s, h) && perso_tile_of(h.category.data()) == mine) {
                p.tiles[p.n++] = info_of(s, h);
            }
        }
    }

    Rect16 list_cell(size_t i) {
        if (i == 0) {
            plan_list();
        }
        const size_t n = std::max<size_t>(1, list_plan.n);
        return cell(i < n ? i : 0, n, grid_for(n));
    }

    const ThemeTileInfo &list_info(size_t i) {
        return list_plan.tiles[std::min(i, list_plan.tiles.size() - 1)];
    }

    // ---- Dessin ----

    string_view_utf8 theme_name(const ThemeTileInfo &info) {
        if (info.kind == Kind::builtin) {
            const theme::Theme &t = theme::get(info.id);
            return t.translated ? _(t.name) : string_view_utf8::MakeCPUFLASH(t.name);
        }
        return string_view_utf8::MakeRAM(info.name.data());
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

    /// Aperçu w × h d'un thème : sa vignette (tiles.art, ou celle de son fichier) recadrée au milieu, ou ses couleurs
    /// sans illustration (le fond, une carte, l'accent)
    void draw_preview(Rect16 r, const ThemeTileInfo &info) {
        if (noted(r)) {
            return;
        }
        char path[96] = "";
        if (info.kind == Kind::perso) {
            tp::slot_path(info.slot, path);
        }
        theme::Tile tile = info.kind == Kind::perso ? theme::Tile(path, info.tile_at, info.tile_size) : theme::Tile(info.kind == Kind::builtin ? info.id : theme::Id::classic);
        const int dx = std::max(0, (theme::tile_w - r.Width()) / 2), dy = std::max(0, (theme::tile_h - r.Height()) / 2);
        draw_pixels(r, [&](int x, int y) {
            if (tile.ok() && x < theme::tile_w && y < theme::tile_h) {
                return tile.at(dx + x, dy + y);
            }
            const bool card = x >= 6 && x < r.Width() - 6 && y >= 7 && y < r.Height() - 7;
            const bool accent = card && y >= r.Height() - 12 && x < r.Width() / 2;
            return accent ? info.accent : card ? info.surface
                                               : info.screen;
        });
    }

    /// Repère du thème actif (ou d'un fichier importé) : coche sur une pastille de l'accent, en haut à droite de l'aperçu
    void draw_check(Rect16 preview) {
        const int16_t inset = int16_t(std::clamp((preview.Height() - 22) / 2, 0, 4)); // dans un bandeau bas aussi
        const Rect16 pill(preview.Right() + 1 - 22 - inset, preview.Top() + inset, 22, 22);
        const Rect16 glyph(pill.Left() + 3, pill.Top() + 3, 16, 16);
        draw_rounded_frame(pill, style::accent, style::accent, style::accent, style::radius_small, 0, std::span<const Rect16>(&glyph, 1));
        draw_icon({ glyph.Left(), glyph.Top() }, img::ok_16x16, style::accent, ropfn { .swap_bw = style::on_accent == COLOR_BLACK ? has_swapped_bw::yes : has_swapped_bw::no });
    }

    /// Copie le fichier de la clé dans la flash externe, puis le range ; rend l'erreur
    tp::Error import_file(const ThemeTileInfo &info) {
        char from[96];
        snprintf(from, sizeof from, "%s/%s", tp::usb_dir, info.file.data());
        struct stat st;
        if (stat(from, &st) != 0) {
            return tp::Error::read;
        }
        if (st.st_size > off_t(tp::max_file_size)) {
            return tp::Error::too_big;
        }
        if (uint32_t(st.st_size) > tp::room()) {
            return tp::Error::full_space;
        }
        char tmp[96];
        snprintf(tmp, sizeof tmp, "%s/od3d_theme_usb.tmp", tp::dir);
        const int in = ::open(from, O_RDONLY), out = ::open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        bool ok = in >= 0 && out >= 0;
        std::array<uint8_t, 512> buf;
        for (ssize_t n; ok && (n = ::read(in, buf.data(), buf.size())) != 0;) {
            ok = n > 0 && ::write(out, buf.data(), size_t(n)) == n;
        }
        if (in >= 0) {
            ::close(in);
        }
        if (out >= 0 && ::close(out) != 0) {
            ok = false;
        }
        if (!ok) {
            ::unlink(tmp);
            return tp::Error::write;
        }
        return tp::install(tmp);
    }

    void show_result(tp::Error e) {
        MsgBoxInfo(_(tp::message(e)), Responses_Ok);
    }

} // namespace

// ---- Mise en place ----

void apply_theme(theme::Id id) {
    od3d_store().od3d_theme.set(uint8_t(id));
    put_builtin(id);
    rebuild_screen();
}

bool apply_perso_theme(uint8_t slot) {
    if (!put_perso(slot)) {
        return false;
    }
    od3d_store().od3d_theme.set(uint8_t(tp::stored_base + slot));
    rebuild_screen();
    return true;
}

void apply_stored_theme() {
    if (const auto slot = current_slot(); slot && put_perso(*slot)) {
        return;
    }
    put_builtin(theme::from_stored(stored())); // un thème personnel absent ou abîmé : Classique
}

void follow_theme_changes() {
    static uint32_t seen = 0;
    if (const uint32_t now = tp::changes; now != seen) {
        seen = now;
        if (current_slot()) {
            if (!put_perso(*current_slot())) {
                od3d_store().od3d_theme.set(uint8_t(theme::Id::classic)); // retiré par le réseau
                put_builtin(theme::Id::classic);
            }
            rebuild_screen();
        }
    }
}

// ---- Tuile de catégorie ----

ThemeCategoryTile::ThemeCategoryTile(window_t *parent, Rect16 body, const ThemeTileInfo &info)
    : Card(parent, style::with_ring(body), nullptr)
    , info(info) {}

void ThemeCategoryTile::draw_content(Rect16 body) {
    // L'aperçu du thème qu'on y trouve (l'actuel s'il en fait partie) en bandeau, puis icône et nom, puis le thème actuel
    // (de l'accent) ou le nombre de thèmes. Pleine largeur (la dernière seule sur sa rangée) : l'aperçu à gauche, à la
    // largeur d'une vignette, le texte à droite. Importer et LED : l'icône et le texte seuls, centrés.
    const bool tool = info.kind == Kind::import || info.kind == Kind::leds;
    const bool wide = body.Width() > 2 * theme::tile_w;
    const Rect16 preview = wide ? Rect16(body.Left() + 4, body.Top() + 4, theme::tile_w, body.Height() - 8)
                                : Rect16(body.Left() + 4, body.Top() + 4, body.Width() - 8, body.Height() - 4 - 3 - height(Font::normal) - height(Font::small) - 2);
    if (!tool) {
        draw_preview(preview, info);
    }
    const img::Resource &icon = info.kind == Kind::builtin ? *categories[size_t(info.category)].icon
        : info.kind == Kind::perso                         ? img::folder_full_16x16
        : info.kind == Kind::import                        ? img::transfer_icon_16x16
                                                           : img::enclosure_16x16;
    const int16_t left = wide && !tool ? preview.Right() + 1 + 10 : body.Left() + 6;
    const int16_t title_y = wide || tool ? body.Top() + (body.Height() - height(Font::normal) - height(Font::small)) / 2 : preview.Bottom() + 1 + 3;
    draw_icon({ left, int16_t(title_y + (height(Font::normal) - icon.h) / 2) }, icon, fill());
    const int16_t x = left + 16 + 6;
    const uint16_t w = body.Right() + 1 - x - 6;
    const string_view_utf8 title = info.kind == Kind::builtin ? _(categories[size_t(info.category)].name)
        : info.kind == Kind::import                           ? _("Import from USB")
        : info.kind == Kind::leds                             ? _("Theme LEDs")
        : info.name[0]                                        ? string_view_utf8::MakeRAM(info.name.data())
                                                              : _("My themes");
    const Font title_font = title.computeNumUtf8Chars() * width(Font::normal) <= w ? Font::normal : Font::small;
    draw_text(Rect16(x, title_y, w, height(Font::normal)), title, title_font, style::text_strong, fill());
    StringViewUtf8Parameters<8> params;
    string_view_utf8 sub;
    Color sub_color = style::text_muted;
    if (info.kind == Kind::import) {
        sub = string_view_utf8::MakeCPUFLASH("OD3D_THEMES");
    } else if (info.kind == Kind::leds) {
        const bool on = od3d_store().od3d_theme_leds.get();
        sub = on ? _("Yes") : _("No");
        sub_color = on ? style::accent : style::text_muted;
    } else if (info.current) {
        sub = info.kind == Kind::builtin ? theme_name(info_of(current_builtin())) : string_view_utf8::MakeRAM(theme::now().name);
        sub_color = style::accent;
    } else {
        sub = info.count == 1 ? _("1 theme") : _("%d themes").formatted(params, int(info.count));
    }
    draw_text(layout::clear_of_corners(body, radius, Rect16(x, title_y + height(Font::normal), w, height(Font::small))), sub, Font::small, sub_color, fill());
}

void ThemeCategoryTile::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if ((event == GUI_event_t::CLICK || event == GUI_event_t::TOUCH_CLICK) && IsEnabled()) {
        click_sound(event == GUI_event_t::TOUCH_CLICK);
        if (info.kind == Kind::leds) {
            auto &item = od3d_store().od3d_theme_leds;
            item.set(!item.get());
            invalidate_content();
            return;
        }
        chosen = { .kind = info.kind, .category = info.category, .name = {} };
        memcpy(chosen.name.data(), info.name.data(), tp::category_size);
        chosen.name.back() = '\0';
        if (info.kind == Kind::import) {
            DIR *d = opendir(tp::usb_dir);
            if (d) {
                closedir(d);
            }
            if (!d) {
                MsgBoxInfo(_("Put .od3t theme files in the OD3D_THEMES folder of the USB stick."), Responses_Ok);
                return;
            }
        }
        open_screen<ScreenThemeList>();
        return;
    }
    Card::windowEvent(sender, event, param);
}

// ---- Tuile de thème ----

ThemeTile::ThemeTile(window_t *parent, Rect16 body, const ThemeTileInfo &info)
    : Card(parent, style::with_ring(body), nullptr)
    , info(info) {}

void ThemeTile::draw_content(Rect16 body) {
    const bool now = info.current;
    const Color name_color = now ? style::accent : style::text_strong; // le thème actuel : son nom de l'accent
    if (info.kind == Kind::import) {
        // « Tout importer »
        draw_icon({ int16_t(body.Left() + (body.Width() - 16) / 2), int16_t(body.Top() + body.Height() / 2 - 20) }, img::transfer_icon_16x16, fill());
        draw_name(Rect16(body.Left() + 4, body.Top() + body.Height() / 2 + 2, body.Width() - 8, height(Font::small)), _("Import all"), style::text_strong, fill());
        return;
    }
    // Un fichier de la clé : son nom de thème et sa catégorie, ou pourquoi il est refusé
    const string_view_utf8 name = info.kind == Kind::file && info.error != tp::Error::ok ? string_view_utf8::MakeRAM(info.name.data()) : theme_name(info);
    if (body.Width() > 2 * theme::tile_w) {
        // Tuile pleine largeur (2 thèmes) : la vignette à gauche, le nom en gras et un trait de l'accent à droite
        const Rect16 image(body.Left() + 4, body.Top() + std::max(4, (body.Height() - theme::tile_h) / 2), theme::tile_w, std::min<int>(theme::tile_h, body.Height() - 8));
        draw_preview(image, info);
        if (now) {
            draw_check(image);
        }
        const int16_t x = image.Right() + 1 + 14;
        const uint16_t w = body.Right() + 1 - x - 8;
        const int16_t y = body.Top() + (body.Height() - height(Font::normal) - 6 - 4) / 2;
        draw_text(Rect16(x, y, w, height(Font::normal)), name, Font::normal, name_color, fill());
        draw_rounded_frame(Rect16(x, y + height(Font::normal) + 6, 64, 4), fill(), info.accent, info.accent, 2, 0);
        return;
    }
    // Grille : la vignette, un trait de l'accent dessous, le nom (les noms de pilotes ne tenaient pas à côté)
    const Rect16 image(body.Left() + 4, body.Top() + 4, body.Width() - 8, body.Height() - 4 - 3 - 2 - height(Font::small) - 2);
    draw_preview(image, info);
    if (now) {
        draw_check(image);
    }
    const Rect16 bar(image.Left(), image.Bottom() + 1, image.Width(), 3);
    draw_rounded_frame(bar, fill(), info.accent, info.accent, 0, 0);
    draw_name(Rect16(image.Left(), bar.Bottom() + 1 + 2, image.Width(), height(Font::small)), name, info.kind == Kind::file && info.error != tp::Error::ok ? style::text_faint : name_color, fill());
}

void ThemeTile::unconditionalDraw() {
    // Le thème actuel : un contour de l'accent, en plus de sa coche et de son nom
    if (!HasValidBackground() && info.current) {
        draw_card(style::accent, 2);
        return;
    }
    Card::unconditionalDraw();
}

void ThemeTile::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (!((event == GUI_event_t::CLICK || event == GUI_event_t::TOUCH_CLICK) && IsEnabled())) {
        Card::windowEvent(sender, event, param);
        return;
    }
    click_sound(event == GUI_event_t::TOUCH_CLICK);
    switch (info.kind) {
    case Kind::builtin:
        if (!info.current) {
            apply_theme(info.id);
        }
        break;
    case Kind::perso:
        if (!info.current) {
            if (!apply_perso_theme(info.slot)) {
                show_result(tp::Error::read);
            }
        } else if (MsgBoxQuestion(_("Delete this theme from the printer?"), Responses_YesNo, 1) == Response::Yes) {
            // Classique d'abord : le fichier n'est plus lu quand il est retiré. Puis retour aux catégories, reconstruites
            // (dans le nouveau thème) : pas de recreate_current() puis close_screen()
            od3d_store().od3d_theme.set(uint8_t(theme::Id::classic));
            put_builtin(theme::Id::classic);
            tp::remove(info.slot);
            chrome::forget_all();
            forget_file_infos();
            Screens::Access()->close_screen();
        }
        break;
    case Kind::file: {
        const tp::Error e = info.error != tp::Error::ok ? info.error : import_file(info);
        info.current = e == tp::Error::ok;
        show_result(e);
        Invalidate();
        break;
    }
    case Kind::import: {
        // Tout importer : chaque fichier valable, puis un bilan (la 1re erreur, s'il y en a)
        size_t added = 0;
        tp::Error first = tp::Error::ok;
        for (size_t i = 0; i + 1 < list_plan.n; ++i) {
            const ThemeTileInfo &t = list_plan.tiles[i];
            const tp::Error e = t.error != tp::Error::ok ? t.error : import_file(t);
            added += e == tp::Error::ok;
            first = first == tp::Error::ok ? e : first;
        }
        StringViewUtf8Parameters<8> params;
        MsgBoxInfo(first == tp::Error::ok ? _("Themes added: %d").formatted(params, int(added)) : _(tp::message(first)), Responses_Ok);
        Screens::Access()->close_screen();
        break;
    }
    case Kind::leds:
        break;
    }
}

// ---- Écrans ----

ScreenThemeCategories::ScreenThemeCategories()
    : ScreenThemeCategories(std::make_index_sequence<max_tiles>()) {}

template <size_t... I>
ScreenThemeCategories::ScreenThemeCategories(std::index_sequence<I...>)
    : Screen(true)
    , changes(tp::changes)
    , header(this, _("Theme"), true)
    , tiles { ThemeCategoryTile(this, category_cell(I), category_info(I))... }
    , tabs(this, TabBar::Tab::settings) {
    for (size_t i = 0; i < tiles.size(); ++i) {
        const bool used = i < category_plan.n;
        tiles[i].set_visible(used);
        tiles[i].set_enabled(used);
    }
    // La catégorie du thème actuel en premier sous la molette
    for (size_t i = 0; i < category_plan.n; ++i) {
        if (category_plan.tiles[i].current) {
            tiles[i].SetFocus();
            break;
        }
    }
}

ScreenThemeList::ScreenThemeList()
    : ScreenThemeList(std::make_index_sequence<max_tiles>()) {}

template <size_t... I>
ScreenThemeList::ScreenThemeList(std::index_sequence<I...>)
    : Screen(true)
    , changes(tp::changes)
    , header(this, chosen.kind == Kind::import ? _("Import from USB") : chosen.kind == Kind::builtin ? _(categories[size_t(chosen.category)].name) : chosen.name[0] ? string_view_utf8::MakeRAM(chosen.name.data()) : _("My themes"), true)
    , tiles { ThemeTile(this, list_cell(I), list_info(I))... }
    , tabs(this, TabBar::Tab::settings) {
    static_assert(max_tiles == 12);
    for (size_t i = 0; i < tiles.size(); ++i) {
        const bool used = i < list_plan.n;
        tiles[i].set_visible(used);
        tiles[i].set_enabled(used);
        if (used && list_plan.tiles[i].current) {
            tiles[i].SetFocus();
        }
    }
}

void ScreenThemeCategories::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP && changes != tp::changes && !HasDialog()) {
        changes = tp::changes;
        Screens::Access()->recreate_current(); // un thème rangé ou retiré par le réseau
        return;
    }
    Screen::windowEvent(sender, event, param);
}

void ScreenThemeList::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    // Pas pendant l'importation depuis la clé : ses coches « ajouté » resteraient perdues
    if (event == GUI_event_t::LOOP && changes != tp::changes && chosen.kind != Kind::import && !HasDialog()) {
        changes = tp::changes;
        Screens::Access()->recreate_current();
        return;
    }
    Screen::windowEvent(sender, event, param);
}

// ---- Élément de menu ----

MI_THEME::MI_THEME()
    : IWindowMenuItem(_("Theme"), nullptr, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_THEME::click(IWindowMenu &) {
    open_screen<ScreenThemeCategories>();
}

} // namespace od3d
