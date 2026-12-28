/// @file
/// OneDrop3D (T105, PLAN_2026-12-10_interface.md §3.6, §3.7 ; plan « affichage » §5.1, §5.2) : ce que montre une
/// opération du filament à la place de l'ancienne fenêtre de chargement, en pages pures (dessinées aussi par le banc
/// d'images) :
/// - la feuille de l'étape en cours (« Préchargement 3 », « Vers le FINDA »), avec « Arrêter » et « Masquer » ;
/// - la feuille d'une question de Prusa (« La couleur est-elle correcte ? ») et ses réponses ;
/// - la feuille de la dernière action échouée (« Échec : Chargement 2 », « Pendant : Insertion », Réessayer, Fermer) ;
/// - l'écran d'une erreur qui demande un geste (erreur du MMU, filament coincé…), qui nomme l'action échouée.
/// Le bandeau d'état lui-même est ui::status_band (en-tête, écran Impression) ; l'écran les remplit dans
/// status_sheet_od3d.hpp et screen_progress_od3d.hpp.
#pragma once

#include "layout_od3d.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>
#include <img_resources.hpp>

namespace od3d {

/// Une feuille courte et ses boutons (étape, question, échec) : un titre, un texte en paragraphe, 1 à 3 boutons
struct StatusSheetModel {
    style::Tone tone = style::Tone::warning; ///< warning : question ; danger : échec
    std::array<char, 48> title {}; ///< l'action : « Chargement 2 », « Échec : Chargement 2 »
    std::array<char, 320> text {}; ///< la consigne de Prusa ; un échec : ce qui est arrivé, puis (texte doux) l'étape, le lien, pourquoi « Réessayer » est éteint
    std::array<ui::Text, 3> buttons {};
    std::array<ui::Look, 3> looks {};
    uint8_t count = 0; ///< boutons, de 1 à 3
    uint8_t focus = ui::no_focus; ///< le bouton ciblé (son numéro)
    std::array<bool, 3> enabled { true, true, true };
    bool busy = false; ///< une étape en cours : l'anneau, et la barre quand l'avancement est connu
    uint8_t spin = 0;
    int8_t percent = -1;
    ui::SheetSize size = ui::SheetSize::small; ///< fit() : à la hauteur du texte, avant de construire la feuille (un échec)
    void fit();
};

/// La feuille (m.size) : le dessous est la page de l'écran ou le fond (ui::Sheet), ici la feuille seule
void draw_status_sheet(ui::Canvas &c, const StatusSheetModel &m);

/// Le bouton i de la feuille : le même pour le dessin et pour la cible
constexpr Rect16 status_sheet_button(uint8_t i, uint8_t n) {
    return ui::sheet_button(ui::SheetSize::small, i, n);
}

/// Une question à deux boutons (confirm, confirm_od3d.hpp) ou un message de Prusa : une icône, le texte en entier, les boutons. Une
/// question d'une ligne, ou sa 1re ligne avant '\n' : en titre ; le reste, l'explication, dessous. fit() après le texte
struct ConfirmModel {
    static constexpr uint8_t lines = 5; ///< dans la petite feuille
    bool fit(); ///< faux : trop long, même pour la grande feuille
    std::array<char, 320> text {}; ///< la question, traduite (210 octets au plus dans les 7 langues, valeurs comprises)
    style::Tone tone = style::Tone::neutral; ///< danger : « Oui » en rouge ; neutral : « Oui » est l'action principale
    std::array<ui::Text, 3> buttons { ui::tr(N_("Yes")), ui::tr(N_("No")) }; ///< leurs mots ; le 1er agit
    uint8_t count = 2;
    uint8_t primary = 0; ///< le bouton en couleur ; un message : celui que Prusa propose d'abord
    bool message = false; ///< un message : son 1er bouton n'est jamais rouge
    bool must_answer() const { return message && count > 1; } ///< comme chez Prusa : seul un bouton la ferme
    uint8_t focus = ui::no_focus; ///< le bouton de la molette
    uint8_t body = 0; ///< fit() : où commence l'explication dans text, après le titre et son '\0' ; 0 : pas de titre
    uint16_t width = 0; ///< fit() : largeur de ses lignes, de longueurs proches (pas un mot seul en bas)
    ui::SheetSize size = ui::SheetSize::small; ///< fit() : à la hauteur du texte
};
void draw_confirm(ui::Canvas &c, const ConfirmModel &m);

/// La question : du titre jusqu'aux boutons
constexpr Rect16 confirm_text(ui::SheetSize s = ui::SheetSize::small) {
    const Rect16 title = ui::sheet_title(s);
    return Rect16::fromLTRB(title.Left(), title.Top(), title.Left() + title.Width(), status_sheet_button(0, 2).Top() - style::gap);
}
static_assert(confirm_text().Height() >= ConfirmModel::lines * style::line_h(style::font_body));

/// La barre d'avancement d'une étape, au bas du texte
constexpr Rect16 status_sheet_bar() {
    return layout::bottom(ui::sheet_text(ui::SheetSize::small), style::h_track);
}

/// L'écran d'une erreur qui demande un geste, sous l'en-tête et sans onglets : un panneau (icône du ton, titre et texte
/// de Prusa, « Pendant : action · étape », lien d'aide), puis les boutons de Prusa, en bas de l'écran
struct LoadErrorModel {
    style::Tone tone = style::Tone::danger; ///< danger : erreur ; warning : à faire ; neutral : information
    ui::Text title {}; ///< le titre de Prusa
    std::array<char, 320> text {}; ///< son texte, traduit (au-delà de 159 octets : en RAM)
    std::array<char, 64> during {}; ///< « Pendant : Chargement 2 · Insertion » ; vide sans action connue
    std::array<char, 16> link {}; ///< « prusa.io/04101 » ; vide sans code
    std::array<char, 32> selector {}; ///< « Sélecteur : 3 », entre ses deux flèches ; vide : il ne peut pas bouger
    static constexpr uint8_t arrow = 3; ///< cible de la flèche gauche ; la droite suit
    std::array<ui::Text, 3> buttons {};
    std::array<ui::Look, 3> looks {};
    uint8_t count = 0;
    uint8_t focus = ui::no_focus;
    bool answered = false; ///< réponse envoyée : boutons éteints, during dit « Démarrage... »
};

/// Le contenu, sous l'en-tête (l'en-tête est une fenêtre de l'écran) : y de 41 au bas de l'écran
inline constexpr Rect16 load_error_area = Rect16::fromLTRB(0, style::header_line.Top() + style::header_line.Height(), style::screen_w, style::screen_h);
void draw_load_error(ui::Canvas &c, const LoadErrorModel &m);
/// Les corps : jusqu'en bas de l'écran, à margin de son bord
inline constexpr Rect16 load_error_page = Rect16::fromLTRB(style::page.Left(), style::top, style::page.Left() + style::page.Width(), style::screen_h - style::margin);
constexpr Rect16 load_error_button(uint8_t i, uint8_t n) {
    return layout::column(layout::bottom(load_error_page, style::h_button), n, i);
}
/// Le sélecteur du MMU, en bas à droite du panneau : flèche, place, flèche
inline constexpr Rect16 load_error_selector = layout::share(layout::bottom(layout::inset(layout::above(load_error_page, style::h_button), style::pad), style::h_button), { 3, 4 }, 1);
constexpr Rect16 load_error_arrow(bool to_the_right) {
    return to_the_right ? layout::right(load_error_selector, style::h_key) : layout::left(load_error_selector, style::h_key);
}

} // namespace od3d
