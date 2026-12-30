/// @file
#include "screen_themes_od3d.hpp"
#include "confirm_od3d.hpp"

#include "layout_od3d.hpp"
#include "menu_items_od3d.hpp"
#include "menu_od3d.hpp"
#include "screen_files_od3d.hpp"
#include "spool_draw.hpp" // coins lissés
#include "why_od3d.hpp"

#include <ScreenHandler.hpp>
#include <marlin_client.hpp>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <feature/od3d/home_od3d.hpp>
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

    static_assert(theme_tile_w == theme::tile_w && theme_tile_h == theme::tile_h, "page_themes_od3d.hpp : la taille des vignettes");
    static_assert(themes_tile(ThemesModel::max_tiles - 1, ThemesModel::max_tiles).Height() >= style::h_tile, "tuiles assez hautes pour le doigt");
    static_assert(size_t(theme::Category::count) + tp::category_tiles + 2 <= ThemesModel::max_tiles);

    // ---- Thème en place ----

    uint8_t stored() {
        return od3d_store().od3d_theme.get();
    }

    std::optional<uint8_t> current_slot() {
        const uint8_t v = stored();
        return v >= tp::stored_base && v < tp::stored_base + tp::slots ? std::optional<uint8_t>(v - tp::stored_base) : std::nullopt;
    }

    /// Pendant une impression, le thème en place ne change pas de fichier (comme le réseau, UI-28)
    std::optional<uint8_t> kept_slot() {
        return marlin_client::is_printing() ? current_slot() : std::nullopt;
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
        // L'écran ouvert se reconstruit à sa place : Close + Open du même écran écrasait l'écran d'en dessous dans la pile
        // (« Screen stack underflow », 08/12)
        Screens::Access()->recreate_current();
    }

    // ---- Catégories ----

    /// Catégories personnelles montrées (la dernière touchée est ouverte par ScreenThemeList)
    tp::Categories perso_categories;

    /// Tuile choisie : une des nôtres, une personnelle (son nom), ou l'importation
    struct Chosen {
        Kind kind = Kind::builtin;
        theme::Category category = theme::Category::classic;
        std::array<char, tp::category_size> name {};
    };
    Chosen chosen;

    /// Un bit par emplacement pris, cherchés au démarrage puis quand un thème est rangé ou retiré : chercher 32 fichiers absents prend
    /// 10 ms, et chaque ouverture le faisait deux fois
    uint32_t taken_slots() {
        static uint32_t seen = UINT32_MAX, taken = 0;
        if (const uint32_t now = tp::changes; now != seen) {
            seen = now;
            taken = tp::stored_slots();
        }
        return taken;
    }

    bool stored_theme(uint8_t slot, tp::Header &h) {
        return taken_slots() >> slot & 1 && tp::read_slot(slot, h);
    }

    void scan_perso_categories() {
        perso_categories = {};
        tp::Header h;
        for (uint8_t s = 0; s < tp::slots; ++s) {
            if (stored_theme(s, h)) {
                perso_categories.add(h.category);
            }
        }
        perso_categories.finish();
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
    ThemeTilePlan plan_categories() {
        ThemeTilePlan p;
        static_assert(std::tuple_size_v<decltype(p.tiles)> == ScreenThemeCategories::max_tiles);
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
            if (!stored_theme(s, h)) {
                continue;
            }
            const size_t i = perso_categories.tile_of(h.category.data());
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
        return p;
    }

    // ---- Thèmes d'une catégorie, ou fichiers de la clé ----

    bool ends_with_od3t(const char *name) {
        const size_t n = strlen(name);
        return n > 5 && strcasecmp(name + n - 5, ".od3t") == 0;
    }

    /// Fichiers *.od3t du dossier OD3D_THEMES de la clé, en-tête lu (11 au plus, puis « Tout importer ») ; rend le nombre
    /// de ceux qui restent au-delà
    size_t plan_files(ThemeTilePlan &p) {
        size_t left = 0;
        DIR *d = opendir(tp::usb_dir);
        if (!d) {
            return left;
        }
        while (dirent *e = readdir(d)) {
            const char *shown = e->lfn ? e->lfn : e->d_name;
            if (!ends_with_od3t(shown) || strlen(e->d_name) >= ThemeTileInfo {}.text.size()) {
                continue;
            }
            if (p.n + 1 >= p.tiles.size()) {
                ++left;
                continue;
            }
            ThemeTileInfo &t = p.tiles[p.n++];
            t = {};
            t.kind = Kind::file;
            strlcpy(t.text.data(), e->d_name, t.text.size()); // nom court : toujours ouvrable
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
                t.name = h.name;
            }
        }
        closedir(d);
        if (p.n) {
            p.tiles[p.n++] = ThemeTileInfo { .kind = Kind::import }; // « Tout importer »
        }
        return left;
    }

    ThemeTilePlan plan_list() {
        ThemeTilePlan p;
        if (chosen.kind == Kind::import) {
            plan_files(p);
            return p;
        }
        if (chosen.kind == Kind::builtin) {
            std::array<theme::Id, size_t(theme::Id::count)> ids;
            const size_t n = theme::in_category(chosen.category, ids);
            for (size_t i = 0; i < n && p.n < p.tiles.size(); ++i) {
                p.tiles[p.n++] = info_of(ids[i]);
            }
            return p;
        }
        // Une catégorie personnelle : les thèmes qui y vont (12 au plus : THEME_PERSO.md, limites)
        const size_t mine = perso_categories.tile_of(chosen.name.data());
        tp::Header h;
        for (uint8_t s = 0; s < tp::slots && p.n < p.tiles.size(); ++s) {
            if (stored_theme(s, h) && perso_categories.tile_of(h.category.data()) == mine) {
                p.tiles[p.n++] = info_of(s, h);
            }
        }
        return p;
    }

    // ---- Modèle de la page ----

    ui::Text theme_title(const ThemeTileInfo &info) {
        if (info.kind == Kind::builtin) {
            const theme::Theme &t = theme::get(info.id);
            return t.translated ? ui::tr(t.name) : ui::raw(t.name);
        }
        return ui::raw(info.name.data());
    }

    ui::Text category_title(const ThemeTileInfo &info) {
        if (info.kind == Kind::builtin) {
            return ui::tr(categories[size_t(info.category)].name);
        }
        return info.name[0] ? ui::raw(info.name.data()) : ui::tr(N_("My themes"));
    }

    /// Sous le nom d'une catégorie : le thème en place s'il en fait partie et porte un autre nom qu'elle, sinon le nombre de thèmes
    /// (dans info.text)
    ui::Text category_line(ThemeTileInfo &info) {
        if (info.current) {
            const ui::Text now = info.kind == Kind::builtin ? theme_title(info_of(current_builtin())) : ui::raw(theme::now().name);
            const ui::Text title = category_title(info);
            const bool both_raw = now.kind() == ui::Text::Kind::ram && title.kind() == ui::Text::Kind::ram;
            if (now != title && !(both_raw && strcmp(now.chars(), title.chars()) == 0)) { // « Classique » s'écrivait deux fois
                return now;
            }
        }
        StringViewUtf8Parameters<8> params;
        (info.count == 1 ? _("1 theme") : _("%d themes").formatted(params, int(info.count))).copyToRAM(info.text.data(), info.text.size());
        return ui::raw(info.text.data());
    }

    /// « LED du thème » : un réglage oui/non, l'interrupteur (il avait l'air d'un lien, comme « Importer de la clé »)
    ui::Accessory leds_toggle() {
        return od3d_store().od3d_theme_leds.get() ? ui::Accessory::toggle_on : ui::Accessory::toggle_off;
    }

    /// La place d'un nom tel qu'il est montré (traduit)
    int16_t shown_word_w(ui::Text t, bool whole) {
        if (t.kind() != ui::Text::Kind::msgid) {
            return themes_word_w(t.chars() ? t.chars() : "", whole);
        }
        std::array<char, 64> text;
        ui::copy_tr(text, t.chars());
        return themes_word_w(text.data(), whole);
    }

    /// Les tuiles de la page : outils, catégories (list : false) ou thèmes (list : true). Les textes pointent dans plan
    ThemesModel model_of(ThemeTilePlan &plan, bool list) {
        using TileKind = ThemesModel::Tile::Kind;
        ThemesModel m;
        m.count = uint8_t(std::min(plan.n, plan.tiles.size()));
        const bool whole = !list && themes_grid(m.count).cols == 2;
        for (size_t i = 0; i < m.count; ++i) {
            ThemeTileInfo &info = plan.tiles[i];
            ThemesModel::Tile &t = m.tiles[i];
            if (info.kind == Kind::import) {
                const bool narrow = themes_narrow(themes_tile(uint8_t(i), m.count));
                t = { .kind = TileKind::tool, .icon = &img::transfer_icon_16x16, .title = ui::tr(list ? N_("Import all") : narrow ? N_("Import") : N_("Import from USB")),
                    .subtitle = narrow ? ui::tr(N_("from USB")) : ui::raw("OD3D_THEMES") };
                if (narrow) {
                    m.word_w = std::max(m.word_w, shown_word_w(t.title, false));
                }
                continue;
            }
            if (info.kind == Kind::leds) {
                t = { .kind = TileKind::tool, .title = ui::tr(N_("Theme LEDs")), .accessory = leds_toggle() };
                if (themes_tile(uint8_t(i), m.count).Width() == style::page.Width()) { // la place de l'explication
                    t.title = ui::tr(N_("Theme LEDs\nThe bar below the screen takes its colors"));
                }
                continue;
            }
            t.kind = list ? TileKind::theme : TileKind::category;
            t.title = list ? theme_title(info) : category_title(info);
            t.subtitle = list ? ui::Text {} : category_line(info);
            t.accent = info.accent;
            t.current = info.current;
            t.dimmed = info.kind == Kind::file && info.error != tp::Error::ok;
            m.word_w = std::max({ m.word_w, shown_word_w(t.title, whole), shown_word_w(t.subtitle, whole) }); // sous une catégorie, le thème en place
        }
        return m;
    }

    /// L'importation se fait dans la tâche de l'interface : l'écran le dit avant de se figer (audit du 22/12, n° 151)
    bool import_wanted() {
        return confirm(N_("Import from the USB drive?\nThis can take a minute: the screen does not move meanwhile."), style::Tone::neutral, N_("Import"), N_("Not now"));
    }

    /// Copie le fichier de la clé dans la flash externe, puis le range ; rend l'erreur
    tp::Error import_file(const ThemeTileInfo &info) {
        char from[96];
        snprintf(from, sizeof from, "%s/%s", tp::usb_dir, info.text.data());
        struct stat st;
        if (stat(from, &st) != 0) {
            return tp::Error::read;
        }
        if (st.st_size > off_t(tp::max_file_size)) {
            return tp::Error::too_big;
        }
        if (uint32_t(st.st_size) > tp::disk_room()) {
            return tp::Error::no_space; // le budget de 2 Mo : install(), qui compte le thème remplacé (GUI-5)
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
        const tp::Error e = tp::install(tmp, nullptr, kept_slot());
        if (current_slot()) {
            (void)theme::boot_art(false); // l'illustration rouverte, son fichier vient peut-être d'être remplacé ; pas put_perso(), qui reconstruit l'écran (GUI-6)
        }
        return e;
    }

    /// Un échec a son son et sa boîte d'avertissement, comme l'image de démarrage (audit du 22/12, n° 157)
    void show_result(tp::Error e) {
        if (e == tp::Error::ok) {
            info_box(tp::message(e));
        } else {
            ui_sounds::play(ui_sounds::Cue::error);
            warn_box(tp::message(e));
        }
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
    (void)taken_slots(); // au démarrage, pas à la première ouverture du choix
    if (const auto slot = current_slot()) {
        if (put_perso(*slot)) {
            return;
        }
        od3d_store().od3d_theme.set(uint8_t(theme::Id::classic)); // le réglage ne garde pas la place d'un thème perdu (comme follow_theme_changes)
    }
    put_builtin(theme::from_stored(stored())); // un thème personnel absent ou abîmé : Classique
}

void follow_theme_changes() {
    if (chosen.kind == Kind::import && Screens::Access()->IsScreenOpened<ScreenThemeList>()) {
        return; // GUI-6 : reconstruit, l'écran d'importation perdrait ses coches « ajouté » ; suivi en le quittant
    }
    if (const int32_t wanted = home::wanted_theme.exchange(home::no_theme); wanted != home::no_theme && wanted != stored()) { // Home Assistant
        if (wanted < tp::stored_base) {
            apply_theme(theme::from_stored(uint8_t(wanted)));
        } else {
            (void)apply_perso_theme(uint8_t(wanted - tp::stored_base)); // retiré entre-temps : l'ancien reste
        }
        return;
    }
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

// ---- Vignettes ----

theme::Tile &ThemeTiles::of(uint8_t i, const ThemeTileInfo &info) {
    const size_t k = i % tiles.size();
    if (!tiles[k] || which[k] != i) {
        which[k] = i;
        if (info.kind == Kind::perso) {
            char path[96];
            tp::slot_path(info.slot, path);
            tiles[k].emplace(path, info.tile_at, info.tile_size);
        } else {
            tiles[k].emplace(info.kind == Kind::builtin ? info.id : theme::Id::classic);
        }
    }
    return *tiles[k];
}

ThemesView::ThemesView(const ThemeTilePlan &plan, const ThemesModel &model, bool checks)
    : plan(plan)
    , model(model)
    , checks(checks) {
    for (uint8_t i = 0; i < model.count; ++i) {
        if (model.tiles[i].kind != ThemesModel::Tile::Kind::tool) {
            previews[i] = themes_preview(themes_tile(i, model.count), model.word_w);
        }
    }
}

namespace {
    /// Ce qu'une vignette montre
    struct ThumbModel {
        Rect16 r;
        const ThemeTileInfo &info;
        ThemeTiles *tiles;
        uint8_t i; ///< sa tuile
        ThemesCrop crop;
        Color around; ///< la tuile telle qu'elle est peinte autour de ses coins
        bool check;
    };

    void draw_theme_thumb(ui::Canvas &c, const ThumbModel &model) {
        // style-debut: vignette d'un thème : lue au fil du dessin dans la flash externe, réduite pour couvrir sa case
        const Rect16 r = model.r;
        const ThemesMock mock(r);
        c.fill(r, model.info.screen);
        c.fill(mock.card, model.info.surface);
        c.fill(mock.bar, model.info.accent);
        if (model.tiles) {
            c.rows(
                r, [](const void *ctx, uint8_t *out, int x0, int x1, int y) {
                    const ThumbModel &m = *static_cast<const ThumbModel *>(ctx);
                    theme::Tile &tile = m.tiles->of(m.i, m.info); // ici seulement : pas pour un repérage, qui regarde des lignes d'avance
                    const ThemesCrop crop = m.crop; // une copie : relue à chaque point sinon
                    const int left = m.r.Left(), sy = crop.y(y - m.r.Top());
                    if (!tile.has(0, sy)) {
                        return;
                    }
                    const uint8_t *const index = tile.row(sy), *const palette = tile.palette();
                    uint8_t *p = out;
                    for (int x = x0 - left; x <= x1 - left; ++x, p += 3) {
                        if (const int sx = crop.x(x); sx >= 0 && sx < theme_tile_w) {
                            const uint8_t *const rgb = palette + 3 * index[sx];
                            p[0] = rgb[2];
                            p[1] = rgb[1];
                            p[2] = rgb[0];
                        }
                    }
                    theme::finish(out, Rect16(int16_t(x0), int16_t(y), uint16_t(x1 - x0 + 1), 1)); // un point tombé sur une couleur clé : ce qu'elle montre là
                },
                &model);
        }
        // Coins arrondis comme le puits que la page peint dessous, lissés sur la tuile
        constexpr int rad = style::radius_small;
        for (int k = 0; k < 4; ++k) {
            const Rect16 corner(int16_t(r.Left() + (k & 1 ? r.Width() - rad : 0)), int16_t(r.Top() + (k & 2 ? r.Height() - rad : 0)), rad, rad);
            c.pixels(
                corner, [](const void *ctx, int x, int y, Color under) {
                    const ThumbModel &m = *static_cast<const ThumbModel *>(ctx);
                    const int lx = x - m.r.Left(), ly = y - m.r.Top();
                    return spool::mix_quarters(under, m.around, spool::corner_beyond_quarters(lx < rad ? lx : m.r.Width() - 1 - lx, ly < rad ? ly : m.r.Height() - 1 - ly, rad));
                },
                &model);
        }
        if (model.check) { // la pastille de l'accent, lissée sur 4 sous-points (en quarts de point, depuis son centre)
            const Rect16 badge = themes_check(r);
            c.pixels(
                badge, [](const void *ctx, int x, int y, Color under) {
                    const Rect16 &b = *static_cast<const Rect16 *>(ctx);
                    int cover = 0;
                    for (int k = 0; k < 4; ++k) {
                        const int dx = 4 * (x - b.Left()) + 1 + 2 * (k & 1) - 2 * b.Width();
                        const int dy = 4 * (y - b.Top()) + 1 + 2 * (k >> 1) - 2 * b.Height();
                        cover += dx * dx + dy * dy <= (2 * b.Width() + 3) * (2 * b.Width() + 3); // un peu plus large que le disque : les coins de la coche (16 px) y tiennent
                    }
                    return Color::mix(under, style::accent, uint8_t(cover * 255 / 4));
                },
                &badge);
            c.icon(point_i16_t { int16_t(badge.Left() + style::ring), int16_t(badge.Top() + style::ring) }, img::ok_16x16,
                style::on_accent == style::text_strong ? ui::IconLook::plain : ui::IconLook::black);
        }
        // style-fin
    }

    void draw_theme_page(ui::Canvas &c, const void *view) {
        const ThemesView &v = *static_cast<const ThemesView *>(view);
        draw_themes(c, v.model);
        for (uint8_t i = 0; i < v.model.count; ++i) {
            if (!c.touches(v.previews[i])) {
                continue;
            }
            const ThemeTileInfo &info = v.plan.tiles[i];
            const ThemesModel::Tile &t = v.model.tiles[i];
            const ui::Skin skin = ui::skin(t.current ? ui::Look::selected : ui::Look::card, ui::state(v.model.chrome.focus, i, !t.off), c.ground());
            draw_theme_thumb(c, { v.previews[i], info, v.tiles, i, ThemesCrop(v.previews[i], info.kind == Kind::builtin ? theme::get(info.id).center : theme_tile_w / 2), skin.fill, v.checks && info.current });
        }
    }
} // namespace

// ---- Écrans ----

namespace {
    /// Cibles au-delà des tuiles de la page : cachées. La tuile du thème en place (ou de sa catégorie) en premier sous la molette
    template <class Zones>
    void show_tiles(const ThemesModel &model, Zones &zones) {
        size_t focus = 0;
        for (size_t i = 0; i < ThemesModel::max_tiles; ++i) {
            if (i >= model.count) {
                zones[i].Hide();
            }
            focus = i < model.count && model.tiles[i].current && !model.tiles[focus].current ? i : focus;
        }
        if (model.count) {
            zones[focus].SetFocus();
        }
    }

    /// Pas d'importation pendant une impression : la clé est à elle, l'écran se figerait (audit du 22/12, n° 61)
    template <class Zones>
    void lock_import(ThemesModel &model, const ThemeTilePlan &plan, Zones &zones) {
        const bool printing = marlin_client::is_printing();
        for (size_t i = 0; i < model.count; ++i) {
            if (plan.tiles[i].kind == Kind::import || plan.tiles[i].kind == Kind::file) {
                model.tiles[i].off = printing;
                zones[i].enable(!printing, ui::why::printing);
            }
        }
    }
} // namespace

ScreenThemeCategories::ScreenThemeCategories()
    : ui::PageScreen(true, draw_theme_page, &view, &model.chrome, style::page_area)
    , changes(tp::changes)
    , plan(plan_categories())
    , model(model_of(plan, false))
    , view(plan, model, false)
    , header(this, ui::tr(N_("Theme")), true)
    , zones(this, [this](uint8_t i) { return themes_tile(i, model.count); })
    , tabs(this, section_tab()) {
    show_tiles(model, zones);
    lock_import(model, plan, zones);
}

ScreenThemeList::ScreenThemeList()
    : ui::PageScreen(true, draw_theme_page, &view, &model.chrome, style::page_area)
    , changes(tp::changes)
    , plan(plan_list())
    , model(model_of(plan, true))
    , view(plan, model, true)
    , header(this, chosen.kind == Kind::import ? _("Import from USB") : chosen.kind == Kind::builtin ? _(categories[size_t(chosen.category)].name)
              : chosen.name[0]                                                                       ? string_view_utf8::MakeRAM(chosen.name.data())
                                                                                                     : _("My themes"),
          true)
    , zones(this, [this](uint8_t i) { return themes_tile(i, model.count); })
    , tabs(this, section_tab()) {
    show_tiles(model, zones);
    lock_import(model, plan, zones);
}

void ScreenThemeCategories::draw() {
    ThemeTiles tiles;
    view.tiles = &tiles;
    ui::PageScreen::draw();
    view.tiles = nullptr;
}

void ScreenThemeList::draw() {
    ThemeTiles tiles;
    view.tiles = &tiles;
    ui::PageScreen::draw();
    view.tiles = nullptr;
}

void ScreenThemeCategories::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP && changes != tp::changes && !HasDialog()) {
        changes = tp::changes;
        Screens::Access()->recreate_current(); // un thème rangé ou retiré par le réseau
        return;
    }
    if (event == GUI_event_t::LOOP) {
        lock_import(model, plan, zones);
    }
    const size_t i = reinterpret_cast<uintptr_t>(param);
    if (event != GUI_event_t::CHILD_CLICK || i >= model.count) {
        ui::PageScreen::windowEvent(sender, event, param);
        return;
    }
    // Une tuile touchée ou cliquée (la cible a déjà fait son son)
    const ThemeTileInfo &info = plan.tiles[i];
    if (info.kind == Kind::leds) {
        auto &item = od3d_store().od3d_theme_leds;
        item.set(!item.get());
        model.tiles[i].accessory = leds_toggle();
        mark(themes_tile(uint8_t(i), model.count));
        return;
    }
    chosen = { .kind = info.kind, .category = info.category, .name = {} };
    memcpy(chosen.name.data(), info.name.data(), tp::category_size);
    chosen.name.back() = '\0';
    if (info.kind == Kind::import) {
        ThemeTilePlan files;
        plan_files(files);
        if (!files.n) { // pas de dossier, ou aucun .od3t dedans (audit du 22/12, n° 150)
            info_box(N_("Put .od3t theme files in the OD3D_THEMES folder of the USB drive."));
            return;
        }
    }
    open_screen<ScreenThemeList>();
}

void ScreenThemeList::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    // Pas pendant l'importation depuis la clé : ses coches « ajouté » resteraient perdues
    if (event == GUI_event_t::LOOP && changes != tp::changes && chosen.kind != Kind::import && !HasDialog()) {
        changes = tp::changes;
        Screens::Access()->recreate_current();
        return;
    }
    if (event == GUI_event_t::LOOP) {
        lock_import(model, plan, zones);
    }
    const size_t i = reinterpret_cast<uintptr_t>(param);
    if (event != GUI_event_t::CHILD_CLICK || i >= model.count) {
        ui::PageScreen::windowEvent(sender, event, param);
        return;
    }
    // Une tuile touchée ou cliquée (la cible a déjà fait son son)
    ThemeTileInfo &info = plan.tiles[i];
    switch (info.kind) {
    case Kind::builtin:
        if (!info.current) {
            apply_theme(info.id);
        }
        break;
    case Kind::perso:
        if (!info.current) {
            if (!apply_perso_theme(info.slot)) {
                show_result(tp::Error::not_found); // le thème rangé ne se relit pas : rien à voir avec la clé
            }
        } else if (info.slot == kept_slot()) {
            // Comme le réseau : pas le thème en place pendant une impression ; la raison, pas « un autre thème
            // s'enregistre » (audit du 22/12, n° 63). L'importation, elle, est éteinte (n° 61)
            info_box(N_("Not while printing."));
        } else if (confirm(N_("Delete this theme from the printer?"), style::Tone::danger, N_("Delete the theme"), N_("Keep the theme"))) {
            // Classique d'abord : le fichier n'est plus lu quand il est retiré. Puis retour aux catégories, reconstruites
            // (dans le nouveau thème) : pas de recreate_current() puis close_screen()
            od3d_store().od3d_theme.set(uint8_t(theme::Id::classic));
            put_builtin(theme::Id::classic);
            if (const tp::Error e = tp::remove(info.slot); e != tp::Error::ok) {
                od3d_store().od3d_theme.set(uint8_t(tp::stored_base + info.slot)); // pas retiré : il reste en place
                put_perso(info.slot);
                show_result(e);
                break;
            }
            chrome::forget_all();
            Screens::Access()->close_screen();
        }
        break;
    case Kind::file: {
        if (info.error == tp::Error::ok && !import_wanted()) {
            break;
        }
        const tp::Error e = info.error != tp::Error::ok ? info.error : import_file(info);
        info.current = model.tiles[i].current = e == tp::Error::ok; // la coche « ajouté » sur sa vignette
        show_result(e);
        mark(themes_tile(uint8_t(i), model.count));
        break;
    }
    case Kind::import: {
        // Tout importer : chaque fichier valable, puis un bilan : combien sont ajoutés, la 1re erreur, combien restent
        // (audit du 22/12, n° 62 et 155)
        if (!import_wanted()) {
            break;
        }
        size_t added = 0;
        tp::Error first = tp::Error::ok;
        ThemeTilePlan files;
        const size_t left = plan_files(files);
        for (size_t k = 0; k + 1 < files.n; ++k) {
            const ThemeTileInfo &t = files.tiles[k];
            const tp::Error e = t.error != tp::Error::ok ? t.error : import_file(t);
            added += e == tp::Error::ok;
            first = first == tp::Error::ok ? e : first;
        }
        std::array<char, 256> report;
        StringBuilder sb(report);
        StringViewUtf8Parameters<8> params, left_params;
        sb.append_string_view(_("Themes added: %d").formatted(params, int(added)));
        if (first != tp::Error::ok) {
            sb.append_string("\n");
            sb.append_string_view(_(tp::message(first)));
        }
        if (left) {
            sb.append_string("\n");
            sb.append_string_view(_("Not imported: %d. Remove the added files from the folder.").formatted(left_params, int(left)));
        }
        if (first == tp::Error::ok) {
            MsgBoxInfo(string_view_utf8::MakeRAM(report.data()), Responses_Ok);
        } else {
            ui_sounds::play(ui_sounds::Cue::error);
            MsgBoxWarning(string_view_utf8::MakeRAM(report.data()), Responses_Ok);
        }
        Screens::Access()->close_screen();
        break;
    }
    case Kind::leds:
        break;
    }
}

// ---- Élément de menu ----

string_view_utf8 theme_name() {
    if (theme::external()) { // REGL-13 : un thème personnel (from_stored rendrait Classique)
        return string_view_utf8::MakeRAM(theme::now().name);
    }
    const theme::Theme &t = theme::get(theme::from_stored(od3d_store().od3d_theme.get()));
    return t.translated ? _(t.name) : string_view_utf8::MakeCPUFLASH(t.name);
}

MI_THEME::MI_THEME()
    : MenuLink(N_("Theme"), &img::palette_16x16) {
    // « Thème », puis le nom de celui en place, comme sur le bloc « Écran »
    _("Theme").copyToRAM(label.data(), label.size());
    const size_t n = strlcat(label.data(), "\n", label.size());
    theme_name().copyToRAM(&label[n], label.size() - n);
    SetLabel(string_view_utf8::MakeRAM(label.data()));
}

void MI_THEME::click(IWindowMenu &) {
    open_screen<ScreenThemeCategories>();
}

} // namespace od3d
