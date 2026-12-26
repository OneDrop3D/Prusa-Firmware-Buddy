/// @file
/// OneDrop3D (interface G) : calculs purs de disposition, testés seuls (tests/unit/feature/od3d/layout_od3d_test.cpp).
/// - Bobines selon le nombre d'outils lu à l'exécution (VirtualToolIndex::enabled_range_size()) : MMU3 = 5, sans MMU
///   = 1, INDX = 3 à 8. Une rangée jusqu'à 5, deux au-delà (8 têtes : 2 rangées de 4, retour du 22/11).
/// - Défilement de la grille des fichiers : la molette avance d'un fichier, la grille d'une rangée ; le doigt la tire
///   rangée par rangée ; un lancer continue de quelques rangées.
#pragma once

#include "style_od3d.hpp"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <Rect16.h>

namespace od3d::layout {

// ---- Disposition v2 (PLAN_2026-12-10_interface.md §2.4) : un écran n'écrit aucune cote ----
// Il part de style::page et découpe avec ces fonctions, à partir des jetons de style::. Ce qui est permis dans un écran :
// des jetons, des nombres d'éléments, des fractions à petits entiers, des largeurs en caractères
// (n * style::char_w(style::font_body)). Une taille qui ne tient pas donne un rectangle vide, jamais négatif.

namespace detail {
    constexpr uint16_t clamp0(int v) {
        return uint16_t(std::max(v, 0));
    }

    /// Part i de free px partagés selon weights ; les px qui restent de la division vont aux premières parts
    constexpr int part(int free, std::initializer_list<uint8_t> weights, uint8_t i, int &offset) {
        int total = 0;
        for (const uint8_t w : weights) {
            total += w;
        }
        if (total == 0 || free <= 0) {
            offset = 0;
            return 0;
        }
        int rest = free;
        for (const uint8_t w : weights) {
            rest -= free * w / total;
        }
        offset = 0;
        uint8_t k = 0;
        for (const uint8_t w : weights) {
            const int size = free * w / total + (k < rest ? 1 : 0);
            if (k == i) {
                return size;
            }
            offset += size;
            ++k;
        }
        return 0; // i hors des parts
    }

    constexpr int share_free(int length, size_t n, int16_t gap) {
        return length - int(n > 0 ? n - 1 : 0) * gap;
    }
} // namespace detail

/// r rétréci de d de chaque côté
constexpr Rect16 inset(Rect16 r, int16_t d) {
    return Rect16(r.Left() + d, r.Top() + d, detail::clamp0(r.Width() - 2 * d), detail::clamp0(r.Height() - 2 * d));
}

/// La bande du haut de r, haute de h
constexpr Rect16 top(Rect16 r, int16_t h) {
    return Rect16(r.Left(), r.Top(), r.Width(), detail::clamp0(std::min<int>(h, r.Height())));
}

/// La bande du bas de r, haute de h
constexpr Rect16 bottom(Rect16 r, int16_t h) {
    const int k = std::clamp<int>(h, 0, r.Height());
    return Rect16(r.Left(), r.Top() + r.Height() - k, r.Width(), uint16_t(k));
}

/// La bande de gauche de r, large de w
constexpr Rect16 left(Rect16 r, int16_t w) {
    return Rect16(r.Left(), r.Top(), detail::clamp0(std::min<int>(w, r.Width())), r.Height());
}

/// La bande de droite de r, large de w
constexpr Rect16 right(Rect16 r, int16_t w) {
    const int k = std::clamp<int>(w, 0, r.Width());
    return Rect16(r.Left() + r.Width() - k, r.Top(), uint16_t(k), r.Height());
}

/// Ce qui reste de r sous top(r, h), après gap px
constexpr Rect16 below(Rect16 r, int16_t h, int16_t gap = style::gap) {
    const int k = std::clamp<int>(h + gap, 0, r.Height());
    return Rect16(r.Left(), r.Top() + k, r.Width(), uint16_t(r.Height() - k));
}

/// Ce qui reste de r au-dessus de bottom(r, h), avant gap px
constexpr Rect16 above(Rect16 r, int16_t h, int16_t gap = style::gap) {
    return Rect16(r.Left(), r.Top(), r.Width(), detail::clamp0(r.Height() - h - gap));
}

/// Ce qui reste de r à droite de left(r, w), après gap px
constexpr Rect16 after(Rect16 r, int16_t w, int16_t gap = style::gap) {
    const int k = std::clamp<int>(w + gap, 0, r.Width());
    return Rect16(r.Left() + k, r.Top(), uint16_t(r.Width() - k), r.Height());
}

/// Ce qui reste de r à gauche de right(r, w), avant gap px
constexpr Rect16 before(Rect16 r, int16_t w, int16_t gap = style::gap) {
    return Rect16(r.Left(), r.Top(), detail::clamp0(r.Width() - w - gap), r.Height());
}

/// La colonne i de r coupé en colonnes de largeurs proportionnelles aux poids : share(r, {2, 3, 2}, i)
constexpr Rect16 share(Rect16 r, std::initializer_list<uint8_t> weights, uint8_t i, int16_t gap = style::gap) {
    int offset = 0;
    const int w = detail::part(detail::share_free(r.Width(), weights.size(), gap), weights, i, offset);
    return Rect16(r.Left() + offset + i * gap, r.Top(), uint16_t(w), r.Height());
}

/// La même en rangées
constexpr Rect16 share_rows(Rect16 r, std::initializer_list<uint8_t> weights, uint8_t i, int16_t gap = style::gap) {
    int offset = 0;
    const int h = detail::part(detail::share_free(r.Height(), weights.size(), gap), weights, i, offset);
    return Rect16(r.Left(), r.Top() + offset + i * gap, r.Width(), uint16_t(h));
}

/// La colonne i de n colonnes égales ; les px qui restent vont aux premières
constexpr Rect16 column(Rect16 r, uint8_t n, uint8_t i, int16_t gap = style::gap) {
    const int free = std::max(r.Width() - (n > 0 ? n - 1 : 0) * gap, 0);
    const int w = n ? free / n : 0, extra = n ? free % n : 0;
    return Rect16(r.Left() + i * (w + gap) + std::min<int>(i, extra), r.Top(), uint16_t(i < n ? w + (i < extra ? 1 : 0) : 0), r.Height());
}

/// La rangée i de n rangées égales ; les px qui restent vont aux premières
constexpr Rect16 row(Rect16 r, uint8_t n, uint8_t i, int16_t gap = style::gap) {
    const int free = std::max(r.Height() - (n > 0 ? n - 1 : 0) * gap, 0);
    const int h = n ? free / n : 0, extra = n ? free % n : 0;
    return Rect16(r.Left(), r.Top() + i * (h + gap) + std::min<int>(i, extra), r.Width(), uint16_t(i < n ? h + (i < extra ? 1 : 0) : 0));
}

/// La case i d'une grille de cols × rows, rangée par rangée
constexpr Rect16 cell(Rect16 r, uint8_t cols, uint8_t rows, uint8_t i, int16_t gap = style::gap) {
    return row(column(r, cols, cols ? i % cols : 0, gap), rows, cols ? i / cols : 0, gap);
}

/// Le rectangle qui englobe a et b (un bouton sur deux colonnes)
constexpr Rect16 join(Rect16 a, Rect16 b) {
    const int l = std::min<int>(a.Left(), b.Left()), t = std::min<int>(a.Top(), b.Top());
    const int r = std::max<int>(a.Left() + a.Width(), b.Left() + b.Width()), btm = std::max<int>(a.Top() + a.Height(), b.Top() + b.Height());
    return Rect16(l, t, uint16_t(r - l), uint16_t(btm - t));
}

/// Un rectangle de w × h au milieu de r
constexpr Rect16 centered(Rect16 r, int16_t w, int16_t h) {
    return Rect16(r.Left() + (r.Width() - w) / 2, r.Top() + (r.Height() - h) / 2, detail::clamp0(w), detail::clamp0(h));
}

/// La ligne de texte i dans un corps, à pad px de ses bords
constexpr Rect16 text_line(Rect16 body, uint8_t i, style::FontRole font = style::font_body, int16_t pad = style::pad) {
    const int h = style::line_h(font);
    return Rect16(body.Left() + pad, body.Top() + pad + i * h, detail::clamp0(body.Width() - 2 * pad), uint16_t(h));
}

/// La place de n lignes de texte, leur encre au milieu de la hauteur de r (style::middle), sur toute sa largeur
constexpr Rect16 lines(Rect16 r, uint8_t n, style::FontRole font = style::font_body) {
    const int h = n * style::line_h(font);
    return Rect16(r.Left(), style::middle(r, h, font, font), r.Width(), uint16_t(h));
}

/// Où commence le texte d'une ligne, d'une note : après sa tuile d'icône
inline constexpr int16_t text_indent = style::pad + style::icon_tile + style::pad_s;

// Gabarits de page (§3.9)
inline constexpr Rect16 footer = bottom(style::page, style::h_button); ///< pied de page : les boutons du bas

/// Bouton i de n du pied de page
constexpr Rect16 footer_button(uint8_t i, uint8_t n = 3) {
    return column(footer, n, i);
}

/// Note de lines lignes au-dessus du pied, à gap_s px de lui
constexpr Rect16 note(uint8_t lines) {
    return bottom(above(style::page, style::h_button, style::gap_s), lines * style::line_h(style::font_body));
}

/// Le corps de la page : du haut de la page à la note (gap_s au-dessus d'elle), ou au pied (gap au-dessus) sans note
constexpr Rect16 body(uint8_t note_lines) {
    return note_lines ? above(above(style::page, style::h_button, style::gap_s), note(note_lines).Height(), style::gap_s)
                      : above(style::page, style::h_button);
}

// Repères (§2.4)
static_assert(column(style::page, 3, 0) == Rect16(8, 46, 150, 226) && column(style::page, 3, 1) == Rect16(166, 46, 149, 226)
    && column(style::page, 3, 2) == Rect16(323, 46, 149, 226));
static_assert(share(bottom(style::page, style::h_tile), { 2, 3, 2 }, 0).Width() == 128 && share(bottom(style::page, style::h_tile), { 2, 3, 2 }, 1).Width() == 192
    && share(bottom(style::page, style::h_tile), { 2, 3, 2 }, 2).Width() == 128 && share(bottom(style::page, style::h_tile), { 2, 3, 2 }, 2).Right() == style::page.Right());
static_assert(cell(style::page, 3, 4, 0).Height() == 51 && cell(style::page, 3, 4, 3).Height() == 51 && cell(style::page, 3, 4, 6).Height() == 50
    && cell(style::page, 3, 4, 9).Height() == 50 && cell(style::page, 3, 4, 11).Bottom() == style::page.Bottom());
static_assert(footer == Rect16(8, 230, 464, 42));
static_assert(note(2) == Rect16(8, 192, 464, 34));
static_assert(body(2) == Rect16(8, 46, 464, 142));
static_assert(body(0) == Rect16(8, 46, 464, 176));

struct Grid {
    uint8_t cols;
    uint8_t rows;
};

inline constexpr uint8_t max_per_row = 5;

/// Colonnes et rangées pour tools outils (au moins un : l'imprimante sans MMU a sa bobine)
constexpr Grid spool_grid(uint8_t tools) {
    if (tools <= max_per_row) {
        return { std::max<uint8_t>(tools, 1), 1 };
    }
    return { uint8_t((tools + 1) / 2), 2 };
}

/// Rect de la bobine i (rangée par rangée) dans area, cases séparées de gap px ; les pixels qui restent de la division
/// vont aux premières colonnes et rangées
constexpr Rect16 spool_cell(Rect16 area, uint8_t tools, uint8_t gap, uint8_t i) {
    const Grid g = spool_grid(tools);
    const int col = i % g.cols, row = i / g.cols;
    const int free_w = area.Width() - (g.cols - 1) * gap, free_h = area.Height() - (g.rows - 1) * gap;
    const int w = free_w / g.cols, extra_w = free_w % g.cols;
    const int h = free_h / g.rows, extra_h = free_h % g.rows;
    return Rect16(area.Left() + col * (w + gap) + std::min(col, extra_w), area.Top() + row * (h + gap) + std::min(row, extra_h),
        w + (col < extra_w ? 1 : 0), h + (row < extra_h ? 1 : 0));
}

// ---- Coins arrondis ----
// Retour du 22/11 (8.0.2.29) : « les bobines sont dans un bloc gris clair, coupé en bas, avec un début d'arrondi ». Le
// fond du texte d'une carte (rect de toute sa largeur) repeignait en carré l'arrondi des coins du bas. Le contenu d'une
// carte reste dans la partie pleine de son corps.

/// Pixel (x, y) d'un corps w × h aux coins de rayon r (relatif au corps) qui garde la couleur pleine : ni dans l'arrondi,
/// ni sur son bord lissé (display::draw_rounded_rect mélange dès que le pixel touche le cercle de rayon r - 3/8)
constexpr bool in_body(int w, int h, int r, int x, int y) {
    if (x < 0 || y < 0 || x >= w || y >= h) {
        return false;
    }
    const int cx = x < r ? x : w - 1 - x, cy = y < r ? y : h - 1 - y;
    if (cx >= r || cy >= r) {
        return true;
    }
    const int dx = 2 * (r - cx) - 1, dy = 2 * (r - cy) - 1; // en demi-pixels, du centre du coin au centre du pixel
    return 16 * (dx * dx + dy * dy) < (8 * r - 3) * (8 * r - 3);
}

/// rect (absolu) tout entier dans la partie pleine de body : ses 4 coins suffisent (elle est convexe)
constexpr bool inside_body(Rect16 body, uint8_t r, Rect16 rect) {
    const int x0 = rect.Left() - body.Left(), x1 = rect.Right() - body.Left();
    const int y0 = rect.Top() - body.Top(), y1 = rect.Bottom() - body.Top();
    const int w = body.Width(), h = body.Height();
    return in_body(w, h, r, x0, y0) && in_body(w, h, r, x1, y0) && in_body(w, h, r, x0, y1) && in_body(w, h, r, x1, y1);
}

/// rect (absolu) rétréci à gauche et à droite jusqu'à ne plus toucher les coins arrondis de body
constexpr Rect16 clear_of_corners(Rect16 body, uint8_t r, Rect16 rect) {
    const int w = body.Width(), h = body.Height();
    const int y0 = rect.Top() - body.Top(), y1 = rect.Bottom() - body.Top();
    int x0 = rect.Left() - body.Left(), x1 = rect.Right() - body.Left();
    while (x0 <= x1 && !(in_body(w, h, r, x0, y0) && in_body(w, h, r, x0, y1))) {
        ++x0;
    }
    while (x1 >= x0 && !(in_body(w, h, r, x1, y0) && in_body(w, h, r, x1, y1))) {
        --x1;
    }
    return Rect16(body.Left() + x0, rect.Top(), x1 >= x0 ? x1 - x0 + 1 : 0, rect.Height());
}

constexpr bool overlap(Rect16 a, Rect16 b) {
    return a.Left() <= b.Right() && b.Left() <= a.Right() && a.Top() <= b.Bottom() && b.Top() <= a.Bottom();
}

inline constexpr uint16_t small_h = style::line_h(style::font_body), normal_h = style::line_h(style::font_title);

/// Contenu d'une carte de bobine de l'accueil (corps body, coins de rayon r) selon sa place : large (sans MMU, INDX 3
/// têtes) bobine à gauche, texte à droite ; basse (INDX 6 à 8 têtes, deux rangées) petite bobine et « n MATIÈRE » ;
/// étroite (MMU3) bobine en haut, « n MATIÈRE » dessous. L'anneau d'une bobine chargée compte dans les marges de toutes :
/// rien ne bouge d'une carte à l'autre. Vérifié à la compilation pour 1 à 8 bobines
struct SpoolParts {
    point_i16_t spool; ///< coin haut gauche du disque ; son image (anneau compris) déborde de 2 px tout autour
    uint8_t d; ///< diamètre
    Rect16 label; ///< « n MATIÈRE », ou la matière seule en gras (carte large d'une seule bobine)
    Rect16 state; ///< état (carte large), vide sinon

    constexpr Rect16 spool_image() const {
        return Rect16(spool.x - 2, spool.y - 2, d + 4, d + 4);
    }
};

constexpr SpoolParts spool_parts(Rect16 body, uint8_t r, bool single) {
    constexpr int16_t ring = style::ring;
    const bool low = body.Height() < style::h_button; // avant la large : 6 et 7 têtes ont deux rangées de cartes larges
    if (low || body.Width() >= 2 * style::h_tile_l) {
        const int16_t pad = low ? style::pad_s : style::pad;
        const uint8_t d = low ? style::spool_s : style::spool_xl;
        const point_i16_t at { int16_t(body.Left() + pad + ring), int16_t(body.Top() + (body.Height() - d) / 2) };
        const Rect16 text = before(after(body, int16_t(pad + d + 2 * ring), style::pad_s), pad, 0);
        if (low) {
            return { at, d, lines(text, 1), Rect16() };
        }
        const style::FontRole font = single ? style::font_title : style::font_body;
        const int16_t y = style::middle(text, style::line_h(font) + small_h, font, style::font_body);
        return { at, d, Rect16(text.Left(), y, text.Width(), style::line_h(font)), Rect16(text.Left(), int16_t(y + style::line_h(font)), text.Width(), small_h) };
    }
    // Du haut du disque au bas du libellé : pad_min de vide au moins en haut et en bas
    // (au milieu avec et sans l'anneau, à un point près : un point de plus que gap_s entre lui et le libellé)
    constexpr int16_t under = style::gap_s + style::line_w + style::ink_bottom(style::font_body) - style::ink_top(style::font_body);
    const uint8_t d = std::min<int>(style::spool_xl, (body.Height() - 2 * style::pad_min - under - ring) & ~1);
    const int16_t top = int16_t(body.Top() + (body.Height() - d - ring - under + 1) / 2);
    const point_i16_t at { int16_t(body.Left() + (body.Width() - d) / 2), top };
    return { at, d, clear_of_corners(body, r, Rect16(body.Left(), int16_t(top + d + ring + style::gap_s + style::line_w - style::ink_top(style::font_body)), body.Width(), small_h)), Rect16() };
}

/// Le contenu tient dans la partie pleine du corps, sans chevauchement
constexpr bool spool_parts_fit(Rect16 body, uint8_t r, bool single) {
    const SpoolParts p = spool_parts(body, r, single);
    return inside_body(body, r, p.spool_image()) && inside_body(body, r, p.label) && !overlap(p.spool_image(), p.label)
        && (p.state.IsEmpty() || (inside_body(body, r, p.state) && !overlap(p.spool_image(), p.state) && !overlap(p.label, p.state)));
}

// ---- Listes (gabarit « liste », PLAN_2026-12-10_interface.md §3.9) ----
// Toutes les listes G (menus de Prusa et les nôtres, menu_od3d.cpp) et le dialogue de choix : lignes de la largeur de la
// page, piste du défilement dans les 6 px de droite.

inline constexpr int16_t list_track_w = style::gap_s; ///< piste du curseur de défilement, à ring px des lignes

/// Zone d'une liste sous l'en-tête, jusqu'au trait des onglets : 5 lignes de h_row, puis le haut de la 6e (coupée net)
inline constexpr Rect16 list = Rect16::fromLTRB(style::page.Left(), style::top, style::page.Left() + style::page.Width() + style::ring + list_track_w, style::tab_line.Top());
/// La même jusqu'à la marge du bas de l'écran : le dialogue de choix et le préchauffage n'ont pas d'onglets
inline constexpr Rect16 list_tall = Rect16::fromLTRB(list.Left(), list.Top(), list.Left() + list.Width(), style::screen_h - style::margin);
static_assert(list == Rect16(8, 46, 470, 229) && list_tall.Height() == 266);

/// Pas des lignes (trait compris) d'une liste de count lignes sur height px : style::h_row quand elle défile ; si elle
/// tient entière au pas h_row_min ou plus, elle remplit sa hauteur, jusqu'à h_row_max (une liste de 6 lignes tient : 38)
constexpr int16_t row_pitch(int count, int height) {
    if (count <= 0 || count * style::h_row_min > height) {
        return style::h_row;
    }
    return int16_t(std::min<int>(height / count, style::h_row_max));
}
static_assert(row_pitch(20, list.Height()) == style::h_row && row_pitch(7, list.Height()) == style::h_row, "une liste qui défile");
static_assert(row_pitch(6, list.Height()) == 38 && row_pitch(5, list.Height()) == 45 && row_pitch(4, list.Height()) == 57
        && row_pitch(1, list.Height()) == 60,
    "une liste qui tient remplit sa hauteur (6 lignes : 38 px, sans défiler)");
static_assert(row_pitch(7, list_tall.Height()) == 38 && row_pitch(8, list_tall.Height()) == style::h_row);

/// La place slot (0 : en haut) d'une liste au pas pitch : la largeur de la page, haute de pitch (trait du haut compris)
constexpr Rect16 list_row(Rect16 list, int16_t pitch, int slot) {
    return Rect16(list.Left(), int16_t(list.Top() + slot * pitch), style::page.Width(), uint16_t(pitch));
}

/// La piste du curseur de défilement : à droite des lignes, toute la hauteur de la liste
constexpr Rect16 list_track(Rect16 list) {
    return right(list, list_track_w);
}

} // namespace od3d::layout

namespace od3d::grid {

/// Ce que montre la grille : first = rang du fichier en haut à gauche (début de rangée), focus = rang du fichier ciblé
struct View {
    int first;
    int focus;
    constexpr bool operator==(const View &) const = default;
};

/// Rang du fichier en haut à gauche de la dernière page (la dernière rangée en bas)
constexpr int max_first(int count, int cols, int rows) {
    const int total_rows = (count + cols - 1) / cols;
    return std::max(0, total_rows - rows) * cols;
}

/// first ramené au début d'une rangée, entre la première et la dernière page
constexpr int clamp_first(int count, int cols, int rows, int first) {
    return std::clamp(first / cols * cols, 0, max_first(count, cols, rows));
}

/// Un cran de molette (step = ±1) : le fichier suivant ou précédent ; la grille avance d'une rangée quand il sort de
/// l'écran. nullopt au bout de la liste : la molette passe aux onglets ou à l'en-tête.
constexpr std::optional<View> step(int count, int cols, int rows, View v, int step) {
    const int next = v.focus + step;
    if (next < 0 || next >= count) {
        return std::nullopt;
    }
    int first = v.first;
    if (next < first) {
        first = next / cols * cols;
    } else if (next >= first + cols * rows) {
        first = (next / cols - rows + 1) * cols;
    }
    return View { first, next };
}

/// first quand le doigt a glissé de dy px depuis first0 (vers le haut, dy < 0 : la suite de la liste) : une rangée par
/// pitch px, dès la moitié ; le contenu suit le doigt rangée par rangée
constexpr int drag(int count, int cols, int rows, int first0, int dy, int pitch) {
    const int rows_moved = (-dy + (dy < 0 ? pitch / 2 : -(pitch / 2))) / pitch;
    return clamp_first(count, cols, rows, first0 + rows_moved * cols);
}

/// Rangées ajoutées par un lancer : rien sous 500 px/s, une par tranche de 500 px/s, 3 au plus (inertie légère).
/// Signe : celui du défilement (doigt vers le haut, vitesse négative : rangées positives).
constexpr int fling_rows(int velocity_px_s) {
    const int rows = std::min((velocity_px_s < 0 ? -velocity_px_s : velocity_px_s) / 500, 3);
    return velocity_px_s < 0 ? rows : -rows;
}

/// Début de la fenêtre du dossier gardée en mémoire (LazyDirView : window entrées à partir de start, -1 = « .. » ;
/// total entrées, « .. » compris) pour montrer les entrées [wanted, wanted + page). start si elles y sont : rien à relire
/// sur la clé. Sinon la fenêtre se recale (une lecture du dossier), la page au bord d'où l'on vient : la suite dans le
/// sens du défilement reste en mémoire.
constexpr int window_start(int total, int window, int start, int wanted, int page) {
    if (wanted >= start && wanted + page <= start + window) {
        return start;
    }
    return std::clamp(wanted < start ? wanted + page - window : wanted, -1, std::max(total - window - 1, -1));
}

} // namespace od3d::grid
