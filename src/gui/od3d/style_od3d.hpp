/// @file
/// OneDrop3D (F1, interface G) : palette et géométrie communes à tous nos écrans (SPEC_G.md §1).
#pragma once

#include "font_od3d.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <Rect16.h>
#include <span>
#include <utils/color.hpp>

namespace od3d::style {

// Palette de la maquette G (SPEC_G.md §1.1). Les couleurs qui changent avec le thème (theme_od3d.hpp, Réglages ›
// Interface › Thème) sont dans Palette ; les autres (textes, échec, courbes, vert de réussite) gardent leur sens et
// restent constantes. « Classique » = la palette de la maquette G, par défaut.
struct Palette {
    Color screen; ///< fond de l'écran (clé du motif de fond, theme_od3d.hpp)
    Color tab_bar; ///< fond de la barre d'onglets
    Color surface; ///< cartes, boutons, bouton des températures
    Color secondary; ///< bouton secondaire, disque du retour
    Color tile; ///< tuile d'icône neutre
    Color line; ///< traits de séparation
    Color thumb_back; ///< fond des vignettes
    Color accent; ///< bouton principal, onglet actif, emplacement chargé
    Color on_accent; ///< texte et icônes sur l'accent
    Color accent_focus; ///< l'accent ciblé par la molette
    Color choice; ///< fond d'un choix sélectionné, ligne réglée à la molette
    Color grid; ///< grille de la carte du plateau
    Color crosshair; ///< l'accent à 45 % sur la carte du plateau
    Color veil; ///< voile uni au-dessus de la fiche d'une bobine qui suit le doigt (spool_sheet_od3d.cpp) : le fond × 0,45
    /// Fond illustré (accueil) : couleur clé que le pilote de l'écran remplace par l'illustration du thème. Classique :
    /// = screen (pas d'illustration). Ne sert qu'au fond, jamais à un texte ou à un trait (doc/od3d/DESIGN.md)
    Color canvas;
    /// Carte de verre sur le fond illustré : l'illustration sous la couleur des cartes (clé). Classique : = surface
    Color glass;
    /// Carte de verre sous la molette (clé) : l'illustration sous la couleur des cartes éclaircie (lighter), le verre reste
    /// du verre (retour du 08/12 la nuit : « ce n'est plus transparent »). Classique : = lighter(surface)
    Color glass_focus;
    Color warning; ///< alert(accent)
};

/// L'alerte d'un thème : jaune ; orange si son accent est jaune ou doré (teinte de 35 à 85°), elle y avait l'air d'un choix
constexpr Color alert(Color accent) {
    const int low = std::min(accent.r, accent.g) - accent.b, high = std::max(accent.r, accent.g) - accent.b;
    return Color::from_raw(12 * low > 7 * high ? 0xFF8C1A : 0xF2C14E);
}

inline constexpr Palette classic {
    .screen = Color::from_raw(0x1B1C1E),
    .tab_bar = Color::from_raw(0x141517),
    .surface = Color::from_raw(0x26282B),
    .secondary = Color::from_raw(0x303337),
    .tile = Color::from_raw(0x34373C),
    .line = Color::from_raw(0x3A3D42),
    .thumb_back = Color::from_raw(0x22242A),
    .accent = COLOR_ORANGE, // #F8651B
    .on_accent = COLOR_BLACK,
    .accent_focus = Color::from_raw(0xFA8B54),
    .choice = Color::from_raw(0x3A2618),
    .grid = Color::from_raw(0x2C3036),
    .crosshair = Color::from_raw(0x824223),
    .veil = Color::from_raw(0x0C0C0D),
    .canvas = Color::from_raw(0x1B1C1E),
    .glass = Color::from_raw(0x26282B),
    .glass_focus = Color::from_raw(0x34373C),
    .warning = Color::from_raw(0xF2C14E),
};

/// Palette en cours : theme::apply() la change, les références ci-dessous la suivent (lues à chaque dessin)
inline Palette palette = classic;

inline const Color &screen = palette.screen;
inline const Color &tab_bar = palette.tab_bar;
inline const Color &surface = palette.surface;
inline const Color &secondary = palette.secondary;
inline const Color &tile = palette.tile;
inline const Color &line = palette.line;
inline const Color &thumb_back = palette.thumb_back;
inline const Color &accent = palette.accent;
inline const Color &on_accent = palette.on_accent;
inline const Color &choice = palette.choice;
inline const Color &grid = palette.grid;
inline const Color &crosshair = palette.crosshair;
inline const Color &veil = palette.veil;
inline const Color &canvas = palette.canvas;
inline const Color &glass = palette.glass;
inline const Color &glass_focus = palette.glass_focus;
inline const Color &warning = palette.warning;
inline constexpr Color text_strong = COLOR_WHITE; ///< titres et valeurs
inline constexpr Color text = Color::from_raw(0xF2F2F2); ///< texte des boutons, de l'en-tête et des listes
inline constexpr Color text_soft = Color::from_raw(0xC9CCD0); ///< texte secondaire clair
inline constexpr Color text_muted = Color::from_raw(0xA9ADB3); ///< sous-titres, heure, onglets inactifs
inline constexpr Color text_faint = Color::from_raw(0x6B6F75); ///< éléments désactivés
inline constexpr Color danger = COLOR_RED_ALERT; ///< #E74626
inline constexpr Color text_danger = Color::from_raw(0xFF8A73);
inline constexpr Color target = Color::from_raw(0x5B5F66); ///< ligne de cible des courbes de température, objet en attente sur le plan des objets
inline constexpr Color handle = Color::from_raw(0x5B5B5B); ///< poignée de la fiche, cadre « MMU n » de l'assistant
// Courbes et jauges : une couleur par rôle
inline constexpr Color curve_blue = Color::from_raw(0x4FA3F7);
inline constexpr Color curve_yellow = Color::from_raw(0xE8C547);
inline constexpr Color curve_green = Color::from_raw(0x5FBF6A);
inline constexpr Color curve_grey = Color::from_raw(0x8A8E94);

/// Contour et coche d'un choix : l'accent ; blancs si l'accent est rouge (teinte à 15° près), un choix y avait l'air d'un échec
inline Color chosen() {
    const Color a = accent;
    return 4 * std::abs(a.g - a.b) < a.r - std::min(a.g, a.b) ? text_strong : a;
}

/// Corps d'un élément ciblé par la molette : un ton plus clair, sans anneau blanc (retour de l'utilisateur, 21/11).
/// Une carte #26282B devient #34373C, la ligne de liste ciblée de SPEC_G.md §1.6 ; l'accent s'éclaircit davantage.
constexpr Color lighter(Color c) {
    const auto up = [](uint8_t v, int d) { return uint8_t(std::min(255, v + d)); };
    return Color::from_rgb(up(c.r, 14), up(c.g, 15), up(c.b, 17));
}

/// Une carte de verre (fond illustré) reste de verre sous la molette : glass_focus, une couleur clé
inline Color focused(Color c) {
    if (c == accent) {
        return palette.accent_focus;
    }
    if (c == glass && glass != surface) {
        return palette.glass_focus;
    }
    return lighter(c);
}

// Tuiles d'icône par famille (SPEC_G.md §1.1)
inline constexpr Color tile_heat = Color::from_raw(0x4A2C1E);
inline constexpr Color tile_filament = Color::from_raw(0x1F3652);
inline constexpr Color tile_motion = Color::from_raw(0x463B1E);
inline constexpr Color tile_network = Color::from_raw(0x1F4436);

// Géométrie (SPEC_G.md §1.3, §1.4, §1.11)
inline constexpr uint16_t screen_w = 480;
inline constexpr uint16_t screen_h = 320;
inline constexpr int16_t margin = 8; ///< marges gauche et droite
inline constexpr uint8_t ring = 2; ///< anneau de focus, dessiné dans une marge de 2 px autour du corps
// Arrondis normés (retour de l'utilisateur, 21/11 : « les bords des cases ne sont pas normés ») : trois tailles
// seulement, plus les pastilles (moitié de la hauteur)
inline constexpr uint8_t radius_small = 8; ///< petites tuiles d'icône, bouton des températures, pastille d'onglet
inline constexpr uint8_t radius = 12; ///< cartes, boutons, listes, panneaux, feuilles, dialogues

// En-tête de 40 px (26 dans la maquette, jugé trop petit sur l'imprimante) ; barre d'onglets de 44 px pour le compenser
inline constexpr Rect16 header = { 0, 0, screen_w, 40 }; ///< en-tête : retour, titre, températures, réseau, heure
inline constexpr Rect16 header_line = { 0, 40, screen_w, 1 };
inline constexpr Rect16 back_touch = { 0, 0, 46, 44 }; ///< zone tactile du retour : 46 × 44, plus grande que son disque
/// Sous l'en-tête : ce que couvrent nos fenêtres et leur voile (l'en-tête reste vivant au-dessus)
inline constexpr Rect16 below_header = Rect16::fromLTRB(0, header_line.Bottom() + 1, screen_w, screen_h);
inline constexpr Rect16 tab_line = { 0, 275, screen_w, 1 };
inline constexpr Rect16 tab_bar_rect = { 0, 276, screen_w, 44 };
inline constexpr uint16_t tab_w = screen_w / 4;
/// Zone des éléments, entre la zone tactile du retour et la barre d'onglets : un élément qui y tient n'est pas sous le retour
inline constexpr Rect16 content = Rect16::fromLTRB(0, back_touch.Bottom() + 1, screen_w, tab_line.Top());
inline constexpr int16_t top = content.Top() + ring; ///< haut du premier corps (46)

/// Rect d'un élément focalisable : son corps agrandi de la marge de l'anneau
constexpr Rect16 with_ring(Rect16 body) {
    return Rect16(body.Left() - ring, body.Top() - ring, body.Width() + 2 * ring, body.Height() + 2 * ring);
}

constexpr bool inside(Rect16 outer, Rect16 r) {
    return r.Left() >= outer.Left() && r.Top() >= outer.Top() && r.Right() <= outer.Right() && r.Bottom() <= outer.Bottom();
}

inline constexpr Rect16 screen_rect = { 0, 0, screen_w, screen_h };
static_assert(inside(screen_rect, header) && inside(screen_rect, tab_bar_rect));
static_assert(header_line.Top() == header.Bottom() + 1 && tab_bar_rect.Top() == tab_line.Bottom() + 1);
static_assert(tab_bar_rect.Bottom() == screen_h - 1, "la barre d'onglets touche le bas de l'écran");
static_assert(tab_w * 4 == screen_w);
static_assert(back_touch.Width() >= 44 && back_touch.Height() >= 44 && tab_bar_rect.Height() >= 44, "cibles tactiles d'au moins 44 px");
static_assert(top == 46 && content.Bottom() == 274);

// ---- Feuille de style v2 (PLAN_2026-12-10_interface.md §2.2) ----
// Des jetons ajoutés ; aucun de ceux d'au-dessus ne change de valeur. Un écran migré n'écrit ni couleur ni cote : il
// pose des composants dans des rectangles calculés par layout:: (layout_od3d.hpp) à partir de ces jetons.

// États : un ton par sens, toujours avec une forme en plus de la couleur (coche, contour, icône)
inline constexpr Color ok = Color::from_raw(0x5FBF6A); ///< réussite : coche, pastille, texte
inline constexpr Color ok_fill = Color::from_raw(0x1F4436); ///< fond d'un bandeau de réussite
inline constexpr Color warning_fill = Color::from_raw(0x463B1E); ///< fond d'un bandeau d'attention
inline constexpr Color danger_fill = Color::from_raw(0x5A2420); ///< fond d'un bandeau d'échec

enum class Tone : uint8_t { neutral, accent, ok, warning, danger };

/// Pastille, contour, repère d'un ton (lit la palette à l'appel : accent dépend du thème)
inline Color tone_color(Tone t) {
    switch (t) {
    case Tone::accent:
        return accent;
    case Tone::ok:
        return ok;
    case Tone::warning:
        return warning;
    case Tone::danger:
        return danger;
    default:
        return text_muted;
    }
}

/// Un texte de ce ton
inline Color tone_text(Tone t) {
    switch (t) {
    case Tone::accent:
        return accent;
    case Tone::ok:
        return ok;
    case Tone::warning:
        return warning;
    case Tone::danger:
        return text_danger;
    default:
        return text;
    }
}

/// Fond d'un bandeau de ce ton
inline Color tone_fill(Tone t) {
    switch (t) {
    case Tone::accent:
        return choice;
    case Tone::ok:
        return ok_fill;
    case Tone::warning:
        return warning_fill;
    case Tone::danger:
        return danger_fill;
    default:
        return secondary;
    }
}

// Espacements (px) : un seul rythme, 4, 8, 12, 16 (doc/od3d/STYLE.md § 2 ; marges_test.cpp le mesure sur chaque page)
inline constexpr int16_t gap = 8; ///< entre deux corps voisins
inline constexpr int16_t gap_s = 4; ///< entre deux corps d'une grille dense (partout dans la page) ; une icône et son libellé dessous
inline constexpr int16_t pad = 12; ///< à gauche et à droite dans une carte, une tuile, une ligne ; entre deux groupes
inline constexpr int16_t pad_s = 8; ///< une icône et son texte ; à gauche et à droite d'un bouton, d'une puce
inline constexpr int16_t pad_l = 16; ///< intérieur d'une feuille
inline constexpr int16_t pad_min = 6; ///< au-dessus et au-dessous d'un texte dans une petite tuile : jamais moins (8 dans une carte)
inline constexpr uint8_t line_w = 1; ///< trait, contour neutre
inline constexpr uint8_t border_w = 2; ///< contour de sélection, d'attention, de danger

// Hauteurs des corps (px). Les conteneurs (panneau, puits, carte de valeur) n'en ont pas : la disposition la donne
inline constexpr int16_t h_chrome = 26; ///< retour, températures, pastille, bandeau d'état
inline constexpr int16_t h_chip = 24; ///< puce : pas de déplacement, ligne du PA
inline constexpr int16_t h_button_s = 34; ///< bouton d'une rangée serrée, bascule
inline constexpr int16_t h_button = 42; ///< LE bouton : pied de page, feuille, question ; deux lignes y ont 6 de vide en haut et en bas
inline constexpr int16_t h_button_l = 48; ///< action principale isolée
inline constexpr int16_t h_row = 42; ///< pas d'une ligne de liste, trait compris ; « Titre\nExplication » y a 6 de vide
inline constexpr int16_t h_row_max = 60;
inline constexpr int16_t h_row_min = 38; ///< une liste qui tient entière à ce pas ne défile pas (6 lignes : 229 / 6)
inline constexpr int16_t h_tile = 48; ///< tuile d'icône à 2 lignes
inline constexpr int16_t h_tile_l = 58; ///< carte de bobine de l'accueil, « MMU »
inline constexpr int16_t h_key = 52; ///< touche carrée (croix de déplacement, « − » et « + »)
inline constexpr int16_t h_bar = 6; ///< barre d'avancement
inline constexpr int16_t h_track = 12; ///< piste de la frise d'impression
inline constexpr int16_t icon = 16;
inline constexpr int16_t icon_tile = 24; ///< tuile d'icône (liste, tuile, raccourci)
inline constexpr int16_t dot = 8; ///< pastille d'état
inline constexpr int16_t toggle_w = 36, toggle_h = 18; ///< interrupteur
inline constexpr int16_t marker_w = 44, marker_h = 3; ///< repère de l'onglet actif

// Vignettes du modèle (thumbnail_od3d.hpp), tailles fixes : grille des fichiers, écran Impression, accueil
inline constexpr int16_t thumb_s_w = 104, thumb_s_h = 57, thumb_m_w = 156, thumb_m_h = 86, thumb_l_w = 187, thumb_l_h = 103;
/// La vignette d'« Avant l'impression » : la 313 × 173 au cinquième (sa taille est dans la clé des caches)
inline constexpr int16_t thumb_xs_w = 62, thumb_xs_h = 34;
/// L'image de l'accueil dans sa case de 187 × 103 : la 313 × 173 aux 9/16
inline constexpr int16_t thumb_home_w = 176, thumb_home_h = 97;

// Diamètres des bobines dessinées
inline constexpr uint8_t spool_xs = 12, spool_s = 16, spool_m = 24, spool_l = 32, spool_xl = 40, spool_xxl = 64, spool_hero = 104;

/// Rayon d'un corps, choisi par le composant lui-même : un écran ne passe jamais un rayon
constexpr uint8_t radius_for(int h) {
    return h > h_button_s ? radius : radius_small;
}

/// Pastille, bandeau d'état, barre, curseur de défilement, disque : moitié de la hauteur
constexpr uint8_t pill(int h) {
    return uint8_t(h / 2);
}

/// Place d'une lettre, pour réserver une largeur avant de connaître le texte (« 14 lettres ») : rien ne se mesure avec
/// (text::width, text_od3d.hpp)
constexpr uint8_t char_w(FontRole role) {
    constexpr uint8_t w[] = { 9, 11, 13, 30 };
    return w[uint8_t(role)];
}

/// L'encre d'une ligne : du haut des capitales au bas des lettres sans queue (vérifié contre les dessins, canvas_od3d.cpp)
constexpr uint8_t ink_top(FontRole role) {
    constexpr uint8_t t[] = { 2, 3, 4, 9 };
    return t[uint8_t(role)];
}
constexpr uint8_t ink_bottom(FontRole role) {
    constexpr uint8_t b[] = { 14, 16, 18, 43 };
    return b[uint8_t(role)];
}
/// Centré pour l'œil : le haut d'un bloc de lignes haut de h (la première en first, la dernière en last) dont l'encre a autant
/// de vide au-dessus qu'au-dessous dans r. Jamais (r.Height() - h) / 2 : la place des accents et celle des queues diffèrent
constexpr int16_t middle(Rect16 r, int h, FontRole first, FontRole last) {
    const int ink = h - ink_top(first) - (line_h(last) - ink_bottom(last));
    return int16_t(r.Top() + (r.Height() - ink) / 2 - ink_top(first));
}
constexpr int16_t middle(Rect16 r, FontRole role = font_body) {
    return middle(r, line_h(role), role, role);
}

/// Les trois choix de la maquette (PLAN_2026-12-10_interface.md §6.2) : l'utilisateur a choisi A, B, A (11/12). Changer
/// de variante = changer une ligne ci-dessous ; ui::skin() et ui::section() les lisent au dessin.
struct Choices {
    bool selection_notch = false; ///< sélection : A, contour accent de 2 px (B : encoche accent de 3 px à gauche)
    bool section_rule = false; ///< titre de section : B, sans filet, collé à sa carte et plus fort (A : filet jusqu'au bord)
    bool card_edge = false; ///< cartes : A, aplat seul (B : aplat et liseré line de 1 px)
};
#ifdef UNITTESTS
inline Choices choices; ///< le banc d'images rend aussi les variantes écartées, pour comparer
#else
inline constexpr Choices choices;
#endif

/// Tout corps d'un écran est dans la page : y 46 à 271, x 8 à 471 (sous l'en-tête, au-dessus des onglets)
inline constexpr Rect16 page = Rect16::fromLTRB(margin, top, screen_w - margin, content.Bottom() - ring);
static_assert(inside(content, with_ring(page)), "l'anneau du focus d'un corps de la page reste dans le contenu");
static_assert(page == Rect16(8, 46, 464, 226));

/// Ce que peint la page d'un écran migré (ui::PageScreen) dont l'en-tête et la barre d'onglets sont leurs propres
/// fenêtres (od3d::Header, od3d::TabBar) : toute la largeur, entre le trait de l'en-tête et celui des onglets
inline constexpr Rect16 page_area = Rect16::fromLTRB(0, header_line.Bottom() + 1, screen_w, tab_line.Top());
static_assert(page_area == Rect16(0, 41, 480, 234) && inside(page_area, with_ring(page)));
static_assert(h_chrome + 2 * ring <= 31, "un élément de l'en-tête et son anneau tiennent dans l'en-tête");

inline constexpr size_t max_gap_rects = 40;

/// Appelle fill(morceau) pour chaque partie d'area qu'aucun des rects ne couvre : bandes horizontales coupées aux bords
/// des rects, puis les intervalles libres de chaque bande, de gauche à droite. Plus de Max rects : fill(area), tout est
/// repeint. Rien sur la pile que quelques entiers (pire chemin d'un dessin : draw_whole, les listes) : chaque bord et
/// chaque intervalle se cherchent parmi les rects, au plus 40 fois 40 comparaisons par bande
template <size_t Max = max_gap_rects, class Fill>
void for_each_gap(Rect16 area, std::span<const Rect16> rects, Fill &&fill) {
    if (rects.size() > Max) {
        fill(area);
        return;
    }
    const int16_t top = area.Top(), bottom = area.Bottom() + 1, right = area.Right() + 1;
    for (int16_t y0 = top; y0 < bottom;) {
        // La bande va jusqu'au prochain bord haut ou bas (+1) d'un rect, coupé à area
        int16_t y1 = bottom;
        for (const Rect16 &r : rects) {
            for (const int16_t e : { std::clamp<int16_t>(r.Top(), top, bottom), std::clamp<int16_t>(r.Bottom() + 1, top, bottom) }) {
                if (e > y0 && e < y1) {
                    y1 = e;
                }
            }
        }
        // Les rects qui touchent la bande la couvrent sur toute sa hauteur (leurs bords sont des bords de bande)
        const auto spans = [&](const Rect16 &r) { return !r.IsEmpty() && r.Top() <= y0 && r.Bottom() >= y1 - 1; };
        int16_t x = area.Left();
        while (x < right) {
            // x couvert : au bout du rect qui va le plus loin ; sinon le morceau libre jusqu'au rect suivant
            int16_t end = x, next = right;
            for (const Rect16 &r : rects) {
                if (spans(r)) {
                    if (r.Left() <= x) {
                        end = std::max<int16_t>(end, r.Right() + 1);
                    } else {
                        next = std::min<int16_t>(next, r.Left());
                    }
                }
            }
            if (end > x) {
                x = end;
                continue;
            }
            fill(Rect16(x, y0, next - x, y1 - y0));
            x = next;
        }
        y0 = y1;
    }
}

/// Peint area d'une passe, de haut en bas : chaque bande du fond (fill) vient juste après les éléments qui commencent à
/// sa hauteur ou au-dessus (draw(i), qui repeint tout rects[i]). Un écran n'apparaît plus en grille de fond vide avant
/// son contenu (retour du 22/11). Un élément qui en chevauche un plus ancien est peint après lui, comme chez Prusa.
template <size_t Max = max_gap_rects, class Draw, class Fill>
void paint_top_down(Rect16 area, std::span<const Rect16> rects, Draw &&draw, Fill &&fill) {
    if (rects.size() > Max) {
        fill(area); // comme for_each_gap : tout le fond, puis les éléments
        for (size_t i = 0; i < rects.size(); ++i) {
            draw(i);
        }
        return;
    }
    std::array<bool, Max> done {};
    const auto draw_one = [&](const auto &self, size_t k) -> void {
        for (size_t i = 0; i < k; ++i) {
            if (!done[i] && rects[i].HasIntersection(rects[k])) {
                self(self, i);
            }
        }
        done[k] = true;
        draw(k);
    };
    const auto draw_above = [&](int16_t y_end) { // les éléments qui commencent avant y_end, le plus haut d'abord
        for (;;) {
            size_t pick = rects.size();
            for (size_t i = 0; i < rects.size(); ++i) {
                if (!done[i] && rects[i].Top() < y_end && (pick == rects.size() || rects[i].Top() < rects[pick].Top())) {
                    pick = i;
                }
            }
            if (pick == rects.size()) {
                return;
            }
            draw_one(draw_one, pick);
        }
    };
    for_each_gap<Max>(area, rects, [&](Rect16 gap) {
        draw_above(gap.Bottom() + 1);
        fill(gap);
    });
    draw_above(INT16_MAX);
}

/// Rectangle arrondi rect (coins de rayon r, contour de bw px ≤ r) peint autour de parts, que leur propriétaire repeint
/// lui-même en entier : plain(morceau, true) pour l'intérieur uni, plain(morceau, false) pour les traits droits du
/// contour, corner(morceau) pour ce qui reste des 4 carrés r × r des coins (lissés). Chaque pixel de rect hors de parts
/// une fois. Trop de parts : rect entier (le contenu se peint ensuite par-dessus, comme avant).
template <class Plain, class Corner>
void for_each_frame_piece(Rect16 rect, uint8_t r, uint8_t bw, std::span<const Rect16> parts, Plain &&plain, Corner &&corner) {
    r = uint8_t(std::min<int>({ r, rect.Width() / 2, rect.Height() / 2 }));
    bw = std::min(bw, r);
    if (parts.size() + 8 > max_gap_rects) {
        parts = {};
    }
    const int16_t l = rect.Left(), t = rect.Top(), w = rect.Width(), h = rect.Height();
    const Rect16 squares[] = { { l, t, r, r }, { int16_t(l + w - r), t, r, r }, { l, int16_t(t + h - r), r, r }, { int16_t(l + w - r), int16_t(t + h - r), r, r } };
    const Rect16 lines[] = { { int16_t(l + r), t, uint16_t(w - 2 * r), bw }, { int16_t(l + r), int16_t(t + h - bw), uint16_t(w - 2 * r), bw },
        { l, int16_t(t + r), bw, uint16_t(h - 2 * r) }, { int16_t(l + w - bw), int16_t(t + r), bw, uint16_t(h - 2 * r) } };
    std::array<Rect16, max_gap_rects> keep;
    size_t n = std::copy(parts.begin(), parts.end(), keep.begin()) - keep.begin();
    for (const Rect16 &k : squares) {
        keep[n++] = k;
    }
    for (const Rect16 &k : lines) {
        keep[n++] = k;
    }
    for_each_gap(rect, std::span<const Rect16>(keep.data(), n), [&](Rect16 p) { plain(p, true); });
    for (const Rect16 &line : lines) {
        if (!line.IsEmpty()) {
            for_each_gap(line, parts, [&](Rect16 p) { plain(p, false); });
        }
    }
    for (const Rect16 &square : squares) {
        if (!square.IsEmpty()) {
            for_each_gap(square, parts, corner);
        }
    }
}

/// Degrés entiers affichés pour la mesure t, quand shown est à l'écran : l'arrondi ne change qu'au-delà de 0,7 °C
/// d'écart (hystérésis de 0,2 °C autour de x,5), sinon les chiffres sautaient à chaque oscillation de la mesure
inline int16_t held_degrees(float t, int16_t shown) {
    return std::abs(t - shown) < 0.7f ? shown : static_cast<int16_t>(std::lround(t));
}

/// INDX sans tête prise (IF-03) : la buse à montrer parmi les mesures des têtes, la plus chaude (la première à égalité).
/// Une tête posée lit -1 °C : toutes posées, la première, montrée « --° »
inline size_t hottest(std::span<const float> temps) {
    return temps.empty() ? 0 : size_t(std::max_element(temps.begin(), temps.end()) - temps.begin());
}

} // namespace od3d::style
