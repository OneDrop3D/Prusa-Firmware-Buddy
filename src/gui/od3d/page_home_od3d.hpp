/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.7, fiche T103) : l'accueil en page, sur l'illustration du thème.
/// Bande des bobines (et « MMU »), carte du dernier fichier (case de la vignette, nom, durée, poids, « Imprimer ») ou de
/// l'impression en cours (avancement, reste, fin, « Voir »),
/// cartes Fichiers, Températures et Contrôle. Géométrie de l'accueil d'avant, au point près là où les illustrations des
/// thèmes en dépendent (case de la scène, zones calmes des textes : utils/od3d/themes_od3d.py, ZONES et WIN). L'écran
/// (ScreenHome, screen_home_od3d.hpp) remplit le modèle et pose une cible (ui::Zone) sur chaque élément actif ; la
/// vignette du dernier fichier est une fenêtre directe posée sur sa case ; l'en-tête et les onglets sont ses fenêtres.
#pragma once

#include "layout_od3d.hpp"
#include "spool_draw.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>
#include <img_resources.hpp>
#include <span>

namespace od3d {

struct HomeModel {
    static constexpr uint8_t max_spools = 8; ///< INDX 8 têtes ; MMU3 : 5 ; sans MMU : 1

    /// Les cibles, dans l'ordre de la molette (une par bobine, puis les autres)
    enum Tag : uint8_t { tag_spool0 = 0,
        tag_mmu = max_spools,
        tag_print,
        tag_files,
        tag_temps,
        tag_control };

    struct Spool {
        spool::Look look {};
        std::array<char, 12> label {}; ///< « 2 PLA » ; seule bobine : la matière seule
        std::array<char, 40> state {}; ///< carte large : « Chargé », « Chargé · ~523 g » (seule bobine), « Vide », « ~523 g », la couleur
        style::Tone tone = style::Tone::neutral; ///< couleur de l'état : accent (chargé), warning (bas), neutral (estompé)
        bool loaded = false; ///< dans la buse : anneau et libellé de l'accent
        bool low = false; ///< bientôt vide : libellé jaune
        bool enabled = true; ///< utilisable (le MMU démarre : non)
    };

    /// Ce que montre la carte du fichier
    enum class File : uint8_t {
        no_usb, ///< « Insérez une clé USB »
        no_file, ///< « Aucun fichier ici : voyez dans les dossiers » (PAGES-18)
        file, ///< le nom ; la vignette se peint sur la case
        reading, ///< clé branchée, sa liste pas encore lue (moins d'une seconde)
        unreadable, ///< la clé ne se lit pas ; nouvel essai chaque seconde
    };

    ui::Chrome chrome = ui::no_chrome; ///< chrome.focus : la cible ciblée (Tag)
    std::array<Spool, max_spools> spools {};
    uint8_t spool_count = 1; ///< bobines montrées (outils jusqu'au dernier activé)
    bool mmu = false; ///< la case « MMU » (firmware avec MMU) ; sinon la bande prend toute la largeur
    bool mmu_label = false; ///< « MMU » sous l'icône (MMU activé) ; sinon « Atelier », ou l'icône seule si le mot ne tient pas
    bool mmu_enabled = true; ///< le MMU répond
    bool control_enabled = true; ///< « Contrôle » : éteint pendant une impression (UI-49 : origine, moteurs coupés)
    File file = File::no_usb;
    bool printing = false; ///< PAGES-7 : la carte montre l'impression en cours, et l'ouvre
    ui::Text name {}; ///< nom du fichier, sans extension ; un '\n' : sur deux lignes (split_name)
    std::array<std::array<char, 12>, 2> facts {}; ///< dernier fichier : « 2 h 14 », « 35 g » ; vides : pas (encore) lus
    std::array<char, 48> print_line {}; ///< « Reste 1 h 23 · fin 14:32 », « Reste 1 h 23 · en pause »
    std::array<char, 8> print_percent {}; ///< « 47 % »
    uint8_t percent = 0; ///< la barre
    bool no_thumb = false; ///< le fichier n'a pas de vignette à montrer (ou la clé est à l'impression) : la case comme sans fichier
    bool scene = false; ///< sans vignette, la case montre l'illustration du thème ; Classique : l'aplat et l'icône du dossier
    ui::Text files_sub {}; ///< « Clé USB » ou « Sans clé »
    const img::Resource *temps_icon = nullptr; ///< ce qui chauffe (l'icône de l'en-tête) ; sinon le thermomètre ; nullptr : l'état prend la ligne
    std::array<char, 24> temps_sub {}; ///< « 45/230° » (chauffe), « Stables », « Encore chaud », « Sans chauffe »
};

// ---- Géométrie : la même pour le dessin et pour les cibles ----
// La case de la vignette ne bouge pas : les illustrations des thèmes sont dessinées pour elle (theme::scene). Elle laisse 62
// points au-dessus de sa carte et 53 dessous : tout est à gap_s, les cartes gardent la place de leurs textes

/// La bande des bobines, sous l'en-tête
inline constexpr Rect16 home_spool_band = layout::top(style::page, style::h_tile_l);
/// « MMU » : la 6e colonne de la bande
inline constexpr Rect16 home_mmu = layout::column(home_spool_band, 6, 5, style::gap_s);

/// Corps de la bobine i sur tools : avec la case du MMU, les 5 premières colonnes de la bande ; sinon toute la bande (1
/// à 8 têtes, deux rangées au-delà de 5). Une bobine absente (i >= tools) : à la place de la première (cible cachée)
constexpr Rect16 home_spool(uint8_t i, uint8_t tools, bool mmu) {
    const Rect16 area = mmu ? layout::before(home_spool_band, home_mmu.Width(), style::gap_s) : home_spool_band;
    return layout::spool_cell(area, tools, style::gap_s, i < tools ? i : 0);
}

/// La carte du dernier fichier : la case de la vignette et gap_s autour (leurs arrondis ont le même centre), toute la largeur
inline constexpr Rect16 home_file = layout::top(layout::below(style::page, style::h_tile_l, style::gap_s), style::thumb_l_h + 2 * style::gap_s);
/// La case de la vignette (187 × 103) : la fenêtre de la scène des thèmes (theme::scene, vérifié par l'écran)
inline constexpr Rect16 home_thumb = layout::left(layout::inset(home_file, style::gap_s), style::thumb_l_w);
/// L'image dedans (176 × 97, 9/16 de la vignette) : ses coins carrés restent sous l'arrondi de la case
inline constexpr Rect16 home_image = layout::centered(home_thumb, style::thumb_home_w, style::thumb_home_h);
/// À droite de la case, à pad des bords de la carte et de la case : deux lignes en haut, les faits et « Imprimer » en bas
inline constexpr Rect16 home_info = layout::after(layout::inset(home_file, style::pad), style::thumb_l_w + style::gap_s - style::pad, style::pad);
/// Les deux lignes, l'encre de la première à pad du haut : « Dernier fichier » (ou le reste et la fin), puis le nom
inline constexpr Rect16 home_latest(home_info.Left(), home_info.Top() - style::ink_top(style::font_body), home_info.Width(), style::line_h(style::font_body));
inline constexpr Rect16 home_name = layout::top(layout::below(home_info, home_latest.Height(), -style::line_w), style::line_h(style::font_title));
inline constexpr Rect16 home_text = layout::join(home_latest, home_name);
/// Un nom sur deux lignes, à la place de « Dernier fichier »
inline constexpr Rect16 home_long_name = layout::top(home_text, 2 * style::line_h(style::font_body));
/// « Imprimer », en bas à droite de la carte (le toucher prend toute la carte)
inline constexpr Rect16 home_print = layout::right(layout::bottom(home_info, style::h_button), 14 * style::char_w(style::font_body));
/// À gauche du bouton : la durée et le poids du fichier, ou l'avancement de l'impression
inline constexpr Rect16 home_facts = layout::before(layout::bottom(home_info, style::h_button), home_print.Width());

/// Coupe en deux lignes un nom de fichier plus large que max points : après le dernier « _ », « - », « . » de la 1re ligne
/// ou à la place de son espace ; au bord s'il n'y en a pas dans sa 2e moitié. name a un octet libre à la fin
constexpr void split_name(std::span<char> name, int max) {
    const std::string_view all(name.data());
    const text::Fit first = text::fit(all, max);
    if (first.whole) {
        return;
    }
    const size_t len = all.size(), half = text::fit(all, max / 2).bytes;
    const size_t edge = first.bytes + (name[first.bytes] == ' '); // une espace juste après le bord tient lieu de coupure
    size_t cut = edge;
    while (cut > half && name[cut - 1] != '_' && name[cut - 1] != '-' && name[cut - 1] != '.' && name[cut - 1] != ' ') {
        --cut;
    }
    cut = cut > half ? cut : edge;
    if (name[cut - 1] == ' ') {
        name[cut - 1] = '\n';
        return;
    }
    for (size_t i = len + 1; i > cut; --i) {
        name[i] = name[i - 1];
    }
    name[cut] = '\n';
}

/// Les cartes du bas, chacune large de deux bobines : Fichiers, Températures, Contrôle
constexpr Rect16 home_bottom(uint8_t i) {
    return layout::column(layout::below(layout::below(style::page, style::h_tile_l, style::gap_s), home_file.Height(), style::gap_s), 3, i, style::gap_s);
}

/// Le contenu : le fond illustré et les cartes (l'en-tête et les onglets sont des fenêtres de l'écran)
void draw_home(ui::Canvas &c, const HomeModel &m);

} // namespace od3d
