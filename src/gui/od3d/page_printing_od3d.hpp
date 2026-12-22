/// @file
/// OneDrop3D (T105, PLAN_2026-12-10_interface.md §6.3 page 3, §7.9) : l'écran Impression en page. À gauche, le puits de
/// l'image du modèle (l'image 156 × 86 est une fenêtre directe de l'écran, PrintThumb, peinte par-dessus) ; à droite,
/// « 47 % », la bobine en cours, le temps qui reste et la hauteur, l'heure de fin ou l'état ; la frise ; le bandeau d'état
/// (une opération du filament, sinon une information : étape du PA, message de Prusa, prochain changement, nom du
/// fichier) ; six blocs du même gabarit, icône et mot court (retour du 17/12) : Vitesse, Paramètres (ou Marquer prête),
/// Live Z, puis Pause et ses états, Veille, Arrêter (ou Accueil). « Arrêter » est dans le coin : au-dessus Live Z, actif
/// au premier millimètre seulement, à gauche Veille ; Pause est à l'autre bout. L'en-tête et les onglets sont des
/// fenêtres de l'écran.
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
    enum Tag : uint8_t { tag_status = 0, tag_speed, tag_adjust, tag_live_z, tag_pause, tag_sleep, tag_stop, tags }; ///< dès tag_speed : les blocs, dans l'ordre de la grille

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
    std::array<char, 20> speed {}; ///< « 100 % », « Soigné »
    std::array<char, 12> live_z {}; ///< « -0.125 mm »
    ui::Text adjust {}, pause {}, stop {}; ///< libellés qui changent avec l'état, et leurs icônes
    const img::Resource *adjust_icon = nullptr, *pause_icon = nullptr, *stop_icon = nullptr;
    bool speed_on = true, live_z_on = true, adjust_on = true, pause_on = true, stop_on = true;
    bool stop_danger = true; ///< « Arrêter » ; à la fin « Accueil »

    /// Fichier stylo (T129) : la pastille de sa couleur à la place de la bobine, « Stylo 1 sur 2 : Noir » sous l'état, le
    /// pictogramme d'un stylo sans image ; « Appui » (tag_adjust, actif : adjust_on) et sa valeur (« +0.10 ») à la place de
    /// Paramètres, rien à la place de Live Z
    bool pen = false;
    std::optional<Color> pen_colour {};
    std::array<char, 40> pen_line {};
    std::array<char, 12> pressure {}; ///< « +0.10 mm »
};

// Géométrie (§6.3, page 3) : le haut (puits et colonne), la frise, le bandeau, les deux rangées de blocs
inline constexpr uint8_t printing_rows = 2;
constexpr Rect16 printing_actions() {
    return layout::bottom(style::page, printing_rows * style::h_button + style::gap_s);
}
constexpr Rect16 printing_upper() {
    return layout::above(style::page, printing_actions().Height(), style::gap_s);
}
constexpr Rect16 printing_status() {
    return layout::bottom(printing_upper(), style::h_chrome);
}
constexpr Rect16 printing_strip() {
    return layout::bottom(layout::above(printing_upper(), style::h_chrome, style::gap_s), style::h_track);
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
static_assert(printing_well().Height() >= printing_image().Height(), "l'image entière tient dans sa case");
constexpr Rect16 printing_column() {
    return layout::share(printing_top(), { 3, 4 }, 1);
}
/// « 47 % » : un chiffre de font_hero par case (seuls les chiffres changés sont recomposés). Ses chiffres laissent des
/// lignes vides dans leur case : elle dépasse un peu en haut, et les lignes de texte (printing_lines) mordent sur son bas
constexpr Rect16 printing_hero() {
    const Rect16 col = printing_column();
    return Rect16(col.Left() + style::pad_s, col.Top() - style::gap_s, col.Width() - 2 * style::pad_s, style::line_h(style::font_hero));
}
/// Le bloc d'une cible (Tag, dès tag_speed)
constexpr Rect16 printing_button(uint8_t tag) {
    return layout::cell(printing_actions(), 3, printing_rows, uint8_t(tag - PrintingModel::tag_speed), style::gap_s);
}

/// Les lignes sous « 47 % », calées au bas de la colonne : le temps qui reste, l'état, puis une 3e (la ligne du stylo
/// d'un fichier stylo, ou celle des préréglages prioritaires)
constexpr Rect16 printing_line(uint8_t i) {
    const Rect16 col = printing_column();
    return layout::row(layout::bottom(Rect16(printing_hero().Left(), col.Top(), printing_hero().Width(), col.Height()), 3 * style::line_h(style::font_body)), 3, i, 0);
}
constexpr Rect16 printing_lines(bool third) {
    return layout::join(printing_line(0), printing_line(third ? 2 : 1));
}

/// Le contenu (l'en-tête et les onglets sont des fenêtres de l'écran)
void draw_printing(ui::Canvas &c, const PrintingModel &m);

} // namespace od3d
