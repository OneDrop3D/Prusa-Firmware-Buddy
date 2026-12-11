/// @file
/// OneDrop3D (T105, PLAN_2026-12-10_interface.md §3.6, §3.7 ; plan « affichage » §5.1, §5.2) : ce que montre une
/// opération du filament à la place de l'ancienne fenêtre de chargement, en pages pures (dessinées aussi par le banc
/// d'images) :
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

/// Un paragraphe : le texte coupé aux espaces et aux '\n', au plus lines lignes de r ; s'il reste du texte, la dernière
/// finit par « ... ». Rend le nombre de lignes peintes. En attente du socle (une ligne par ui::label, aucun composant ne
/// coupe aux espaces) ; la consigne et le texte d'une erreur de Prusa sont longs
uint8_t paragraph(ui::Canvas &c, Rect16 r, const ui::Text &t, style::FontRole font, Color fg, uint8_t lines, Align_t align = Align_t::LeftCenter());

/// Une feuille courte et ses boutons (question, échec) : un titre, un texte en paragraphe, 1 à 3 boutons
struct StatusSheetModel {
    style::Tone tone = style::Tone::warning; ///< warning : question ; danger : échec
    std::array<char, 48> title {}; ///< l'action : « Chargement 2 », « Échec : Chargement 2 »
    std::array<char, 200> text {}; ///< la consigne de Prusa, ou « Pendant : étape », l'erreur et son lien
    std::array<ui::Text, 3> buttons {};
    std::array<ui::Look, 3> looks {};
    uint8_t count = 0; ///< boutons, de 1 à 3
    uint8_t focus = ui::no_focus; ///< le bouton ciblé (son numéro)
    std::array<bool, 3> enabled { true, true, true };
};

/// La feuille (SheetSize::small) : le dessous est la page de l'écran ou le fond (ui::Sheet), ici la feuille seule
void draw_status_sheet(ui::Canvas &c, const StatusSheetModel &m);

/// Le bouton i de la feuille : le même pour le dessin et pour la cible
constexpr Rect16 status_sheet_button(uint8_t i, uint8_t n) {
    return ui::sheet_button(ui::SheetSize::small, i, n);
}

/// L'écran d'une erreur qui demande un geste, sous l'en-tête et sans onglets : un panneau (icône du ton, titre et texte
/// de Prusa, « Pendant : action · étape », lien d'aide), puis les boutons de Prusa dans le pied
struct LoadErrorModel {
    style::Tone tone = style::Tone::danger; ///< danger : erreur ; warning : à faire ; neutral : information
    ui::Text title {}; ///< le titre de Prusa
    std::array<char, 320> text {}; ///< son texte, traduit (au-delà de 159 octets : en RAM)
    std::array<char, 64> during {}; ///< « Pendant : Chargement 2 · Insertion » ; vide sans action connue
    std::array<char, 16> link {}; ///< « prusa.io/04101 » ; vide sans code
    std::array<ui::Text, 3> buttons {};
    std::array<ui::Look, 3> looks {};
    uint8_t count = 0;
    uint8_t focus = ui::no_focus;
};

/// Le contenu, sous l'en-tête (l'en-tête est une fenêtre de l'écran) : y de 41 au bas de l'écran
inline constexpr Rect16 load_error_area = Rect16::fromLTRB(0, style::header_line.Top() + style::header_line.Height(), style::screen_w, style::screen_h);
void draw_load_error(ui::Canvas &c, const LoadErrorModel &m);
constexpr Rect16 load_error_button(uint8_t i, uint8_t n) {
    return layout::footer_button(i, n);
}

} // namespace od3d
