/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.13, fiche T109) : le choix du thème en page. Les catégories
/// (Réglages › Écran › Thème), puis les thèmes d'une catégorie, en tuiles qui remplissent la page : leur grille dépend de
/// leur nombre (1 × 2, 2 × 2, 3 × 2, 3 × 3, 3 × 4 ; seule sur sa rangée, la dernière prend toute la largeur).
///
/// Une tuile de thème ou de catégorie a une case d'aperçu où l'écran pose une fenêtre directe : la vignette de la scène
/// (tiles.art, ou celle du fichier d'un thème personnel), ou les couleurs du thème quand il n'en a pas ; la coche du thème
/// en place est peinte dessus. Où est cette case, selon la place :
/// - rangée pleine largeur (1 ou 2 tuiles, la dernière seule) : à gauche, toute la vignette (réduite si la rangée est
///   basse), le texte à droite ;
/// - grille large (2 rangées) : en haut, le nom dessous ;
/// - grille serrée (3 ou 4 rangées, retour du 08/12 : « fins bandeaux ») : à gauche sur toute la hauteur, le nom à droite,
///   sur deux lignes s'il le faut (10 caractères par ligne : « Schumacher », « Verstappen »).
/// Les outils (importer depuis la clé, tout importer, LED du thème) sont des tuiles d'icône (ui::tile).
#pragma once

#include "layout_od3d.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <img_resources.hpp>

namespace od3d {

/// Vignettes de tiles.art et des thèmes personnels (theme::tile_w, tile_h : screen_themes_od3d.cpp le vérifie)
inline constexpr uint16_t theme_tile_w = 220, theme_tile_h = 94; // style: taille des vignettes générées (utils/od3d/themes_od3d.py, THEME_PERSO.md)

struct ThemesModel {
    static constexpr uint8_t max_tiles = 12; ///< 4 rangées de 3 : la plus grande catégorie (écuries), les catégories

    struct Tile {
        enum class Kind : uint8_t {
            theme, ///< un thème (ou un fichier de la clé) : aperçu, nom, trait de son accent
            category, ///< une catégorie : aperçu du thème qu'on y trouve, nom, nombre de thèmes ou thème actuel
            tool, ///< importer, tout importer, LED : titre (deux lignes s'il le faut), puis l'icône et le sous-titre
        };
        Kind kind = Kind::theme;
        const img::Resource *icon = nullptr; ///< outil
        ui::Text title {}, subtitle {};
        style::Tone tone = style::Tone::neutral; ///< sous-titre d'un outil (warning : à faire)
        Color accent {}; ///< l'accent du thème montré (une donnée du thème, pas un jeton de la palette en place)
        /// Le thème en place (ou importé à l'instant), la catégorie qui le contient : aspect selected (contour de l'accent ;
        /// une coche sur l'aperçu d'un thème). Pas de texte de l'accent : il n'atteint pas 4,5:1 sur une tuile ciblée
        bool current = false;
        bool dimmed = false; ///< fichier refusé : nom éteint
        bool off = false; ///< importation pendant une impression : tuile éteinte
        ui::Accessory accessory = ui::Accessory::none; ///< outil réglage oui/non (LED du thème) : l'interrupteur à droite
    };

    ui::Chrome chrome {}; ///< chrome.focus : la tuile ciblée (son numéro)
    std::array<Tile, max_tiles> tiles {};
    uint8_t count = 0;
    uint8_t word_chars = max_word_chars; ///< le plus long mot des noms (grille serrée : la place du texte)

    static constexpr uint8_t max_word_chars = 10; ///< « Schumacher », « Verstappen »
    static constexpr uint8_t count_chars = 9; ///< « 12 thèmes » sous le nom d'une catégorie : sa ligne tient en entier (TEST-4)
};

/// Grille de n tuiles
struct ThemesGrid {
    uint8_t cols, rows;
};
constexpr ThemesGrid themes_grid(uint8_t n) {
    return n <= 2 ? ThemesGrid { 1, 2 } : n <= 4 ? ThemesGrid { 2, 2 } : n <= 6 ? ThemesGrid { 3, 2 } : n <= 9 ? ThemesGrid { 3, 3 } : ThemesGrid { 3, 4 };
}

/// Corps de la tuile i sur n (une tuile au-delà : à la place de la première) ; seule sur sa rangée, la dernière prend
/// toute la largeur
constexpr Rect16 themes_tile(uint8_t i, uint8_t n) {
    const ThemesGrid g = themes_grid(n);
    const uint8_t at = i < n ? i : 0;
    const Rect16 r = layout::cell(style::page, g.cols, g.rows, at);
    if (g.cols > 1 && at + 1 == n && at % g.cols == 0) {
        return layout::join(r, layout::cell(style::page, g.cols, g.rows, at + g.cols - 1));
    }
    return r;
}

enum class ThemesPlace : uint8_t { row, wide, dense };

constexpr ThemesPlace themes_place(Rect16 body) {
    return body.Width() > 2 * theme_tile_w ? ThemesPlace::row : body.Height() >= 2 * style::h_tile ? ThemesPlace::wide
                                                                                                      : ThemesPlace::dense;
}

/// Le plus long mot d'un texte UTF-8, en caractères, borné à ThemesModel::max_word_chars (un mot plus long finit par
/// « ... »)
constexpr uint8_t themes_word_chars(const char *utf8) {
    uint8_t longest = 0, now = 0;
    for (const char *p = utf8; p && *p; ++p) {
        const uint8_t b = uint8_t(*p);
        now = b == ' ' || b == '\n' ? 0 : (b & 0xC0) == 0x80 ? now : uint8_t(now + 1);
        longest = std::max(longest, now);
    }
    return std::min(longest, ThemesModel::max_word_chars);
}
static_assert(themes_word_chars("Michael Schumacher") == 10 && themes_word_chars("Kimi R\xC3\xA4ikk\xC3\xB6nen") == 9);

/// Hauteur du texte sous l'aperçu d'une grille large : un titre et une ligne
inline constexpr int16_t themes_text_h = style::line_h(style::font_title) + style::line_h(style::font_body);

/// Case d'aperçu d'une tuile de thème ou de catégorie (la fenêtre directe de l'écran s'y pose). En grille serrée, le texte
/// garde la place du plus long mot des noms de la page (word_chars, compté par l'écran : 8 pour les écuries,
/// 10 pour les pilotes), l'aperçu prend le reste (au moins un tiers)
constexpr Rect16 themes_preview(Rect16 body, uint8_t word_chars) {
    const Rect16 inner = layout::inset(body, style::gap_s);
    switch (themes_place(body)) {
    case ThemesPlace::row: { // toute la vignette, réduite si la rangée est basse (la dernière tuile d'une grille de 3 × 3)
        const int16_t w = std::min<int16_t>(theme_tile_w, inner.Height() * theme_tile_w / theme_tile_h);
        return layout::centered(layout::left(inner, w), w, std::min<int16_t>(theme_tile_h, inner.Height()));
    }
    case ThemesPlace::wide:
        return layout::top(inner, inner.Height() - themes_text_h - style::gap_s);
    case ThemesPlace::dense:
        break;
    }
    const int16_t text_w = word_chars * style::char_w(style::font_body);
    return layout::left(inner, std::max<int16_t>(inner.Width() / 3, inner.Width() - text_w - style::gap_s));
}

/// Où va le texte d'une tuile à aperçu
constexpr Rect16 themes_text(Rect16 body, uint8_t word_chars) {
    const Rect16 inner = layout::inset(body, style::gap_s);
    const Rect16 preview = themes_preview(body, word_chars);
    switch (themes_place(body)) {
    case ThemesPlace::row:
        return layout::after(inner, preview.Right() + 1 - inner.Left(), style::pad);
    case ThemesPlace::wide:
        return layout::below(inner, preview.Height(), style::gap_s);
    case ThemesPlace::dense:
        break;
    }
    return layout::after(inner, preview.Width(), style::gap_s);
}

// ---- La vignette (fenêtre directe de l'écran, et le banc d'images) ----

/// Le point de la vignette montré en (x, y) (absolus) de la case r : la vignette réduite juste assez pour couvrir la case
/// (jamais agrandie), centrée ; hors d'elle (case plus grande, rangée pleine largeur) : x = -1, les couleurs du thème
struct ThemesSource {
    int16_t x, y;
};
inline constexpr int themes_unit = 256; ///< échelle en 1/256
constexpr ThemesSource themes_source(Rect16 r, int x, int y) {
    const int scale = std::min(themes_unit, std::max(r.Width() * themes_unit / theme_tile_w, r.Height() * themes_unit / theme_tile_h));
    const int sx = (theme_tile_w - r.Width() * themes_unit / scale) / 2 + (x - r.Left()) * themes_unit / scale;
    const int sy = (theme_tile_h - r.Height() * themes_unit / scale) / 2 + (y - r.Top()) * themes_unit / scale;
    const bool in = sx >= 0 && sx < theme_tile_w && sy >= 0 && sy < theme_tile_h;
    return in ? ThemesSource { int16_t(sx), int16_t(sy) } : ThemesSource { -1, -1 };
}
static_assert(themes_source(Rect16(0, 0, theme_tile_w, theme_tile_h), theme_tile_w - 1, theme_tile_h - 1).x == theme_tile_w - 1);
static_assert(themes_source(Rect16(0, 0, theme_tile_w / 2, theme_tile_h / 2), 0, 0).x == 0, "réduite de moitié : toute la vignette");
static_assert(themes_source(Rect16(0, 0, theme_tile_w + 2 * style::gap, theme_tile_h), 0, 0).x == -1, "jamais agrandie : bord du thème");

/// Sans vignette (Classique, thème personnel qui n'en a pas) : le fond du thème, une carte, un trait de son accent
constexpr Color themes_mock(Rect16 r, int x, int y, Color screen, Color surface, Color accent) {
    const Rect16 card = layout::inset(r, style::pad_s);
    const Rect16 bar = layout::left(layout::bottom(layout::inset(card, style::pad_s), style::marker_h), card.Width() / 2);
    const auto inside = [x, y](Rect16 b) { return x >= b.Left() && x <= b.Right() && y >= b.Top() && y <= b.Bottom(); };
    return inside(bar) ? accent : inside(card) ? surface : screen;
}

/// La coche du thème en place, posée par la vignette dans le coin bas droit de sa case : une pastille de l'accent (en
/// haut, elle cachait une étoile du palmarès d'un pilote)
constexpr Rect16 themes_check(Rect16 preview) {
    const int16_t d = style::icon + 2 * style::ring;
    return layout::right(layout::bottom(layout::inset(preview, style::gap_s), d), d);
}

/// Le contenu : le fond de la page et les tuiles (l'en-tête et les onglets sont des fenêtres de l'écran)
void draw_themes(ui::Canvas &c, const ThemesModel &m);

} // namespace od3d
