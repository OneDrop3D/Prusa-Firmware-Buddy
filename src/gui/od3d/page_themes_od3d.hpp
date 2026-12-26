/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.13, fiche T109) : le choix du thème en page. Les catégories
/// (Réglages › Écran › Thème), puis les thèmes d'une catégorie, en tuiles qui remplissent la page : leur grille dépend de
/// leur nombre (1 × 2, 2 × 2, 3 × 2, 2 × 4, 3 × 3, 3 × 4) ; la dernière va jusqu'au bout de sa rangée.
///
/// Une tuile de thème ou de catégorie a une case d'aperçu où l'écran pose une fenêtre directe : la vignette de la scène
/// (tiles.art, ou celle du fichier d'un thème personnel), ou les couleurs du thème quand il n'en a pas ; la coche du thème
/// en place est peinte dessus. Où est cette case, selon la place :
/// - tuile haute et pas plus large que la vignette (themes_stacked) : en haut, le nom au milieu dessous ;
/// - sinon à gauche, sur toute la hauteur, le texte à droite ; dans une tuile basse, le nom d'un thème sur deux lignes s'il le
///   faut (« Michael / Schumacher »).
/// Les outils sont des tuiles d'icône (importer : ui::tile ; dans une case étroite, l'icône à la place de l'aperçu) ou une ligne à
/// interrupteur (LED du thème : ui::row).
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
            tool, ///< importer, tout importer (icône, titre, sous-titre) ; LED (« Titre\nExplication » et l'interrupteur)
        };
        Kind kind = Kind::theme;
        const img::Resource *icon = nullptr; ///< outil
        ui::Text title {}, subtitle {};
        Color accent {}; ///< l'accent du thème montré (une donnée du thème, pas un jeton de la palette en place)
        /// Le thème en place (ou importé à l'instant), la catégorie qui le contient : aspect selected (contour de l'accent ;
        /// une coche sur l'aperçu d'un thème). Pas de texte de l'accent : il n'atteint pas 4,5:1 sur une tuile ciblée
        bool current = false;
        bool dimmed = false; ///< fichier refusé : nom éteint
        bool off = false; ///< importation pendant une impression : tuile éteinte
        ui::Accessory accessory = ui::Accessory::none; ///< outil réglage oui/non (LED du thème) : l'interrupteur à droite
    };

    ui::Chrome chrome = ui::no_chrome; ///< chrome.focus : la tuile ciblée (son numéro)
    std::array<Tile, max_tiles> tiles {};
    uint8_t count = 0;
    int16_t word_w = 0; ///< la place du texte à côté de l'aperçu, la même dans toute la page (themes_word_w)
};

/// Grille de n tuiles
struct ThemesGrid {
    uint8_t cols, rows;
};
constexpr ThemesGrid themes_grid(uint8_t n) {
    return n <= 2 ? ThemesGrid { 1, 2 } : n <= 4 ? ThemesGrid { 2, 2 } : n <= 6 ? ThemesGrid { 3, 2 } : n <= 8 ? ThemesGrid { 2, 4 } : n <= 9 ? ThemesGrid { 3, 3 } : ThemesGrid { 3, 4 };
}

/// Corps de la tuile i sur n (une tuile au-delà : à la place de la première), à gap_s les unes des autres comme les Réglages ; la
/// dernière va jusqu'au bout de sa rangée
constexpr Rect16 themes_tile(uint8_t i, uint8_t n) {
    const ThemesGrid g = themes_grid(n);
    const uint8_t at = i < n ? i : 0;
    const Rect16 r = layout::cell(style::page, g.cols, g.rows, at, style::gap_s);
    return at + 1 == n ? layout::join(r, layout::cell(style::page, g.cols, g.rows, uint8_t(at / g.cols * g.cols + g.cols - 1), style::gap_s)) : r;
}

/// Une tuile basse : le nom en petit, sur deux lignes au plus
constexpr bool themes_low(Rect16 body) {
    return body.Height() < 2 * style::h_tile;
}
/// Une tuile de trois par rangée : « Importer / de la clé », le nom du dossier n'y tient pas
constexpr bool themes_narrow(Rect16 body) {
    return body.Width() < theme_tile_w;
}
/// L'aperçu au-dessus du nom (sinon à sa gauche)
constexpr bool themes_stacked(Rect16 body) {
    return !themes_low(body) && body.Width() <= theme_tile_w + 2 * style::pad_s;
}

/// La place que demande un nom à côté de l'aperçu : son plus long mot, ou lui entier (whole : une catégorie dans la grille de
/// 2 × 4, où son nombre de thèmes prend la 2e ligne)
constexpr int16_t themes_word_w(std::string_view utf8, bool whole = false) {
    int longest = 0;
    for (size_t at = 0; at < utf8.size();) {
        const size_t end = whole ? utf8.size() : std::min(utf8.find_first_of(" \n", at), utf8.size());
        longest = std::max(longest, text::width(utf8.substr(at, end - at)));
        at = end + 1;
    }
    return int16_t(longest);
}
static_assert(themes_word_w("Kimi R\xC3\xA4ikk\xC3\xB6nen") == text::width("R\xC3\xA4ikk\xC3\xB6nen"));

/// Hauteur du texte sous l'aperçu d'une tuile haute : un titre et une ligne
inline constexpr int16_t themes_text_h = style::line_h(style::font_title) + style::line_h(style::font_body);

/// Case d'aperçu d'une tuile de thème ou de catégorie (la fenêtre directe de l'écran s'y pose). À côté du texte : toute la
/// vignette, ou ce que le texte (word_w) lui laisse, au moins un cinquième de la tuile
constexpr Rect16 themes_preview(Rect16 body, int16_t word_w) {
    const Rect16 inner = layout::inset(body, style::gap_s);
    if (themes_stacked(body)) {
        return layout::top(inner, inner.Height() - themes_text_h - style::gap_s);
    }
    const int16_t h = std::min<int16_t>(theme_tile_h, inner.Height()), edge = int16_t((body.Height() - h) / 2);
    const int16_t room = std::max<int16_t>(body.Width() - edge - style::pad_s - word_w - style::pad, body.Width() / 5);
    const int16_t w = std::min<int16_t>(room, h * theme_tile_w / theme_tile_h);
    return Rect16(int16_t(body.Left() + edge), int16_t(body.Top() + edge), uint16_t(w - w % style::gap_s), uint16_t(h)); // la même largeur dans une rangée plus haute d'un point
}

/// Où va le texte d'une tuile à aperçu : dessous, au milieu ; ou à droite
constexpr Rect16 themes_text(Rect16 body, int16_t word_w) {
    const Rect16 preview = themes_preview(body, word_w);
    const int16_t right = int16_t(body.Left() + body.Width()), bottom = int16_t(body.Top() + body.Height());
    return themes_stacked(body) ? Rect16::fromLTRB(int16_t(body.Left() + style::pad_min), int16_t(preview.Top() + preview.Height()), int16_t(right - style::pad_min), bottom)
                                : Rect16::fromLTRB(int16_t(preview.Left() + preview.Width() + (themes_low(body) ? style::pad_s : style::pad)), body.Top(), int16_t(right - style::pad), bottom);
}

// ---- La vignette (fenêtre directe de l'écran, et le banc d'images) ----

inline constexpr int themes_unit = 256; ///< échelle en 1/256

/// Ce qu'une case montre de la vignette, calculé une fois par case : la vignette réduite juste assez pour la couvrir (jamais
/// agrandie), coupée autour de center (theme::Theme)
struct ThemesCrop {
    int scale, left = 0, top;
    constexpr explicit ThemesCrop(Rect16 r, int center = theme_tile_w / 2)
        : scale(std::min(themes_unit, std::max(r.Width() * themes_unit / theme_tile_w, r.Height() * themes_unit / theme_tile_h)))
        , top((theme_tile_h - r.Height() * themes_unit / scale) / 2) {
        const int shown = r.Width() * themes_unit / scale; // ce que la case montre de la largeur de la vignette
        const int middle = (theme_tile_w - shown) / 2;
        // Jamais plus à gauche que l'avant du sujet : on voyait le bout du mur du garage, et le pilote était coupé
        left = shown < theme_tile_w ? std::max(std::clamp(center - shown / 2, 0, theme_tile_w - shown), std::min(middle, center - 24)) : middle;
    }
    /// Le point de la vignette montré en (x, y) de la case ; hors d'elle (case plus grande) : les couleurs du thème
    constexpr int x(int at) const { return left + at * themes_unit / scale; }
    constexpr int y(int at) const { return top + at * themes_unit / scale; }
};
static_assert(ThemesCrop(Rect16(0, 0, theme_tile_w, theme_tile_h)).x(theme_tile_w - 1) == theme_tile_w - 1);
static_assert(ThemesCrop(Rect16(0, 0, theme_tile_w / 2, theme_tile_h / 2)).x(0) == 0, "réduite de moitié : toute la vignette");
static_assert(ThemesCrop(Rect16(0, 0, theme_tile_w + 2 * style::gap, theme_tile_h)).x(0) < 0, "jamais agrandie : bord du thème");
static_assert(ThemesCrop(Rect16(0, 0, 60, theme_tile_h), 150).x(30) == 150 && ThemesCrop(Rect16(0, 0, 60, theme_tile_h), 210).x(59) == theme_tile_w - 1, "autour du sujet, sans sortir de la vignette");

/// Sans vignette (Classique, thème personnel qui n'en a pas) : le fond du thème, une carte, un trait de son accent
struct ThemesMock {
    Rect16 card, bar;
    constexpr explicit ThemesMock(Rect16 r) {
        const int16_t edge = r.Width() < style::h_tile ? style::gap_s : style::pad_s; // une case étroite garde son trait
        card = layout::inset(r, edge);
        bar = layout::left(layout::bottom(layout::inset(card, edge), style::marker_h), card.Width() / 2);
    }
    constexpr Color at(point_i16_t p, Color screen, Color surface, Color accent) const {
        return bar.Contain(p) ? accent : card.Contain(p) ? surface : screen;
    }
};

/// La coche du thème en place, posée par la vignette dans le coin bas droit de sa case : une pastille de l'accent (en
/// haut, elle cachait une étoile du palmarès d'un pilote)
constexpr Rect16 themes_check(Rect16 preview) {
    const int16_t d = style::icon + 2 * style::ring;
    return layout::right(layout::bottom(layout::inset(preview, style::gap_s), d), d);
}

/// Le contenu : le fond de la page et les tuiles (l'en-tête et les onglets sont des fenêtres de l'écran)
void draw_themes(ui::Canvas &c, const ThemesModel &m);

} // namespace od3d
