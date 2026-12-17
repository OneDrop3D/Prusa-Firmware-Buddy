/// @file
/// OneDrop3D (T105, PLAN_2026-12-10_interface.md §6.3 page 3, §7.9) : l'écran Impression en page. À gauche, le puits de
/// l'image du modèle (l'image 156 × 86 est une fenêtre directe de l'écran, PrintThumb, peinte par-dessus) ; à droite,
/// « 47 % », la bobine en cours, le temps qui reste et la hauteur, l'heure de fin ou l'état ; la frise ; le bandeau d'état
/// (une opération du filament, sinon une information : étape du PA, message de Prusa, prochain changement, nom du
/// fichier) ; le pied de 5 colonnes : Vitesse et Live Z (étiquette au-dessus, valeur dessous), Ajuster (ou Marquer
/// prête), Pause et ses états, Arrêter (ou Accueil). L'en-tête et les onglets sont des fenêtres de l'écran.
#pragma once

#include "layout_od3d.hpp"
#include "spool_draw.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>
#include <optional>

namespace od3d {

struct PrintingModel {
    enum Tag : uint8_t { tag_status = 0, tag_cancel, tag_speed, tag_live_z, tag_adjust, tag_pause, tag_stop };

    ui::Chrome chrome {}; ///< chrome.focus : la cible ciblée (son tag)
    uint8_t percent = 0; ///< la frise
    bool image = false; ///< l'image du modèle est à l'écran (fenêtre directe) : le puits sans son icône
    std::array<char, 8> hero {}; ///< « 47 % »
    bool has_spool = false;
    spool::Look spool {};
    std::array<char, 16> spool_label {}; ///< « 2 · PLA »
    std::array<char, 40> remaining {}; ///< « Reste 1 h 23 · Z 12.4 mm », à la fin la durée
    std::array<char, 24> state {}; ///< « fin 14:32 », « en pause », « arrêtée », « terminée »
    /// Consignes d'un préréglage prioritaire sur le fichier (buse, plateau, chambre) : « 215° » ; vide : le fichier ou la main
    std::array<std::array<char, 6>, 3> preset {};
    ui::Status status {}; ///< une opération du filament, sinon Kind::info
    std::array<char, 12> speed {}, live_z {}; ///< « 100 % », « 0.000 »
    ui::Text adjust {}, pause {}, stop {}; ///< libellés des 3 boutons
    bool speed_on = true, live_z_on = true, adjust_on = true, pause_on = true, stop_on = true;
    bool stop_danger = true; ///< « Arrêter » ; à la fin « Accueil »

    /// Fichier stylo (T129) : la pastille de sa couleur à la place de la bobine, « Stylo 1 sur 2 : Noir » sous l'état, le
    /// pictogramme d'un stylo sans image ; au pied « Appui − » (tag_speed, actif : speed_on), l'appui réglé (« +0.10 »),
    /// « Appui + » (tag_adjust, actif : adjust_on) à la place de Vitesse, Live Z et Ajuster
    bool pen = false;
    std::optional<Color> pen_colour {};
    std::array<char, 40> pen_line {};
    std::array<char, 8> pressure {};
};

// Géométrie (§6.3, page 3) : le haut (puits et colonne), la frise, le bandeau, le pied
constexpr Rect16 printing_upper() {
    return layout::above(style::page, style::h_button);
}
constexpr Rect16 printing_status() {
    return layout::bottom(printing_upper(), style::h_chrome);
}
constexpr Rect16 printing_strip() {
    return layout::bottom(layout::above(printing_upper(), style::h_chrome, style::gap_s), style::h_track + 2 * style::gap_s);
}
constexpr Rect16 printing_top() {
    return layout::above(layout::above(printing_upper(), style::h_chrome, style::gap_s), printing_strip().Height(), style::gap_s);
}
/// Le puits de l'image (la case peut bouger, pas l'image : 156 × 86, centrée)
constexpr Rect16 printing_well() {
    return layout::share(printing_top(), { 3, 4 }, 0);
}
constexpr Rect16 printing_image() {
    return layout::centered(printing_well(), style::thumb_m_w, style::thumb_m_h);
}
constexpr Rect16 printing_column() {
    return layout::share(printing_top(), { 3, 4 }, 1);
}
/// « 47 % » : un chiffre de font_hero par case (seuls les chiffres changés sont recomposés)
constexpr Rect16 printing_hero() {
    return layout::text_line(printing_column(), 0, style::font_hero, style::pad_s);
}
constexpr Rect16 printing_button(uint8_t i) {
    return layout::column(layout::footer, 5, i);
}

/// Les lignes sous « 47 % » : le temps qui reste, l'état, et la ligne du stylo ou des préréglages (third)
constexpr Rect16 printing_lines(bool third) {
    const Rect16 hero = printing_hero();
    const uint8_t lines = third ? 3 : 2;
    return Rect16(printing_column().Left(), int16_t(hero.Top() + hero.Height()), printing_column().Width(), uint16_t(lines * style::line_h(style::font_body)));
}

/// Le contenu (l'en-tête et les onglets sont des fenêtres de l'écran)
void draw_printing(ui::Canvas &c, const PrintingModel &m);

} // namespace od3d
