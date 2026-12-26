/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.8, fiche T104) : l'onglet Imprimer (grille des fichiers) en page.
/// Quatre cartes en 2 × 2, à gap_s : un puits en haut (la vignette 104 × 57, une fenêtre directe de l'écran, FileThumb, peinte
/// après le flux ; sans image, l'icône du fichier ou du dossier reste), puis, à pad_s des bords, le nom, « 2 h 14 · 38 g »
/// (ou « Dossier », « Retour ») et les bobines employées. La carte ciblée a le bas plus clair. Curseur de défilement dans la marge droite ;
/// dossier vide ou pas de clé : une phrase au milieu. L'écran (ScreenFiles, screen_files_od3d.hpp) remplit le modèle,
/// pose une cible (ui::Zone) sur le bas de chaque carte ; l'en-tête et les onglets sont ses fenêtres.
#pragma once

#include "layout_od3d.hpp"
#include "spool_draw.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>

namespace od3d {

struct FileGridModel {
    static constexpr uint8_t cols = 2, rows = 2, places = cols * rows;
    static constexpr uint8_t max_spools = 8; ///< emplacements : 8 têtes de l'INDX au plus (print_info::max_tools)

    /// Une carte. Ses textes sont gardés ici : un écran tient dans 4 192 o (ScreenFactory::Storage)
    struct Card {
        enum class Kind : uint8_t {
            none, ///< pas d'entrée (fin de liste) : rien, le fond de la page
            file,
            folder, ///< « Dossier » sous le nom
            up, ///< dossier parent : « Retour », « Dossier précédent »
        };
        Kind kind = Kind::none;
        uint8_t spools = 0; ///< bit s : le fichier emploie la bobine de l'emplacement s (une bobine par bit, de gauche à droite)
        std::array<char, 32> name {}; ///< nom de la pièce (print_info::part_name), coupé par l'écran
        std::array<char, 8> layer {}; ///< « 0.2 mm », à droite du nom ; vide : inconnue, ou pas la place
        std::array<char, 24> info {}; ///< fichier : « 2 h 14 · 38 g »
        bool waiting = false; ///< son image la couvre, ou arrive : le puits sans icône
    };

    ui::Chrome chrome = ui::no_chrome; ///< chrome.focus : la carte ciblée (son numéro)
    std::array<Card, places> cards {};
    std::array<Color, max_spools> colors {}; ///< couleur de la bobine de chaque emplacement
    uint8_t no_spool = 0; ///< bit s : pas de bobine sur l'emplacement s
    int count = 0; ///< entrées du dossier, « .. » compris : le curseur, et la phrase quand il n'y en a aucune
    int first = 0; ///< rang de la carte en haut à gauche
    bool subfolder = false; ///< dans un sous-dossier : « .. » compte dans count
    /// Pourquoi le dossier n'est pas encore montré : ne pas dire « aucun fichier »
    enum class Wait : uint8_t {
        none,
        reading,
        upload, ///< la clé et le tas sont à un envoi
        unreadable, ///< nouvel essai chaque seconde
    };
    Wait wait = Wait::none;
    bool usb = true; ///< dossier vide : « Pas de fichier imprimable » ; sans clé : « Insérez une clé USB »
};

/// Corps de la carte i (rangée par rangée)
constexpr Rect16 grid_card(uint8_t i) {
    return layout::cell(style::page, FileGridModel::cols, FileGridModel::rows, i, style::gap_s);
}
/// Le bas de la carte : nom, durée, bobines ; l'encre de ses deux lignes à pad_s de ses bords. La cible de la molette : son
/// focus ne repeint pas la vignette
constexpr Rect16 grid_text(uint8_t i) {
    return layout::bottom(grid_card(i), style::line_h(style::font_body) + style::ink_bottom(style::font_body) - style::ink_top(style::font_body) + 2 * style::pad_s);
}
/// Le puits de la carte : la vignette et sa marge
constexpr Rect16 grid_well(uint8_t i) {
    return layout::above(grid_card(i), grid_text(i).Height(), 0);
}
/// L'image de la vignette (104 × 57, fenêtre directe de l'écran) : sa taille est dans la clé des caches
constexpr Rect16 grid_image(uint8_t i) {
    return layout::centered(grid_well(i), style::thumb_s_w, style::thumb_s_h);
}
/// Le curseur de défilement, dans la marge droite
constexpr Rect16 grid_track() {
    return layout::centered(Rect16(style::page.Left() + style::page.Width(), style::page.Top(), style::margin, style::page.Height()), style::gap_s, style::page.Height());
}
/// Toute la grille et son curseur : ce qu'un défilement recompose
constexpr Rect16 grid_area() {
    return layout::join(style::page, grid_track());
}

/// Page vide : un disque, un titre, deux lignes d'aide
constexpr Rect16 grid_empty() {
    return layout::centered(style::page, style::page.Width() - 2 * style::h_tile, style::h_tile + style::gap + style::line_h(style::font_title) + style::gap_s + 2 * style::line_h(style::font_body));
}
/// La clé se lit dans un sous-dossier (« Retour » au-dessus) : l'anneau, puis la phrase, dans la moitié basse
constexpr Rect16 grid_wait() {
    return layout::centered(layout::bottom(style::page, style::page.Height() / 2), style::page.Width(), style::icon + style::gap + style::line_h(style::font_title));
}
/// L'anneau qui tourne : à la place de l'icône de la page vide, ou au-dessus de la phrase d'un sous-dossier
constexpr Rect16 grid_ring(bool subfolder) {
    return layout::centered(subfolder ? layout::top(grid_wait(), style::icon) : layout::top(grid_empty(), style::h_tile), style::icon, style::icon);
}

static_assert(grid_well(3).Height() >= style::thumb_s_h + 2 * style::gap_s, "la vignette à gap_s des bords de son puits");
static_assert(grid_image(0).Top() > style::with_ring(grid_text(0)).Bottom() || style::with_ring(grid_text(0)).Top() > grid_image(0).Bottom(),
    "le focus d'une carte ne repeint pas sa vignette");
static_assert(grid_track().Left() > style::with_ring(grid_card(3)).Right() && grid_track().Right() < style::screen_w);

/// Le contenu : le fond de la page, les cartes, le curseur (l'en-tête et les onglets sont des fenêtres de l'écran)
void draw_file_grid(ui::Canvas &c, const FileGridModel &m);

} // namespace od3d
