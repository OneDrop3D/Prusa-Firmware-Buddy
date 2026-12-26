/// @file
/// OneDrop3D (T105, PLAN_2026-12-10_interface.md §6.3 page 3, §7.9) : l'écran Impression en page. À gauche, le puits de
/// l'image du modèle (l'image 156 × 86 est une fenêtre directe de l'écran, PrintThumb, peinte par-dessus) ; à droite, trois
/// lignes : ce que dit le grand nombre et la bobine en cours ; en grand, le temps qui reste (22/12 : c'est ce qu'on cherche de
/// loin ; l'avancement, l'image et la frise le montrent déjà) et la hauteur ; l'heure de fin ou l'état et « 47 % ». La frise ;
/// le bandeau d'état (une opération du filament) ou, sans boîte, une information (étape du PA, message de Prusa, prochain
/// changement, nom du fichier) et à sa droite les consignes d'un préréglage, ou la suite quand c'est fini ; six blocs du même gabarit, icône et mot court (retour du 17/12) : Vitesse, Paramètres (ou Marquer prête),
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

    ui::Chrome chrome = ui::no_chrome; ///< chrome.focus : la cible ciblée (son tag)
    uint8_t percent = 0; ///< la frise
    bool image = false; ///< l'image du modèle est à l'écran (fenêtre directe) : le puits sans son icône
    ui::Text head {}; ///< ce que dit le grand nombre : « Reste », à la fin « Durée », sans estimation « Imprimé »
    /// Le grand nombre : lettres, chiffres, lettres, chiffres : « ~ » 1 « h » 23, « » 45 « min », « » 47 « % »
    std::array<std::array<char, 6>, 4> hero {};
    std::array<char, 8> share {}; ///< « 47 % » ; vide quand c'est le grand nombre
    bool has_spool = false;
    spool::Look spool {};
    std::array<char, 16> spool_label {}; ///< « 2 · PLA »
    std::array<char, 16> height {}; ///< « Z 12.4 mm » ; à la fin le filament utilisé, « 38 g »
    std::array<char, 24> state {}; ///< « Fin 14:32 », « En pause », « Arrêtée », « Terminée »
    /// Consignes d'un préréglage prioritaire sur le fichier (buse, plateau, chambre) : « 215° » ; vide : le fichier ou la main.
    /// À droite du bandeau au repos
    std::array<std::array<char, 6>, 3> preset {};
    ui::Status status {}; ///< une opération du filament, sinon Kind::info
    std::array<char, 20> speed {}; ///< « 100 % », « Soigné »
    std::array<char, 12> live_z {}; ///< « -0.125 mm »
    ui::Text adjust {}, pause {}, sleep {}, stop {}; ///< libellés qui changent avec l'état, et leurs icônes
    const img::Resource *adjust_icon = nullptr, *pause_icon = nullptr, *stop_icon = nullptr;
    bool speed_on = true, live_z_on = true, adjust_on = true, pause_on = true, stop_on = true;
    bool resume = false; ///< « Reprendre » : l'action principale, en accent
    bool stop_danger = true; ///< « Arrêter » ; à la fin « Accueil »

    /// Fichier stylo (T129) : son numéro, son nom (last_line) et la pastille de sa couleur à la place de la bobine, le
    /// pictogramme d'un stylo sans image ; « Appui » (tag_adjust, actif : adjust_on) et sa valeur (« +0.10 ») à la place de
    /// Paramètres et de Live Z
    bool pen = false;
    std::optional<Color> pen_colour {};
    std::array<char, 40> last_line {}; ///< le stylo, « 2/3 · Rouge » ; à la fin, à droite du bandeau : « Retirez la pièce »
    std::array<char, 12> pressure {}; ///< « +0.10 mm »
};

// Géométrie (§6.3, page 3) : le haut (puits et colonne), la frise, le bandeau, les deux rangées de blocs, tout à gap_s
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
    return layout::bottom(layout::above(printing_upper(), style::h_chrome, style::gap_s), style::h_track - style::gap_s);
}
constexpr Rect16 printing_top() {
    return layout::above(layout::above(printing_upper(), style::h_chrome, style::gap_s), printing_strip().Height(), style::gap_s);
}
/// Le puits de l'image (la case peut bouger, pas l'image : 156 × 86, centrée) : ses coins arrondis tiennent à côté d'elle
constexpr Rect16 printing_well() {
    return layout::left(printing_top(), style::thumb_m_w + 2 * style::radius);
}
constexpr Rect16 printing_image() {
    return layout::centered(printing_well(), style::thumb_m_w, style::thumb_m_h);
}
static_assert(printing_well().Height() >= printing_image().Height(), "l'image entière tient dans sa case");
/// La colonne du temps : trois lignes, pad_s entre leurs encres et aux bords
constexpr Rect16 printing_column() {
    return layout::after(printing_top(), printing_well().Width(), style::gap_s);
}
constexpr Rect16 printing_line(int16_t ink_top, style::FontRole font) {
    const Rect16 col = printing_column();
    return Rect16(col.Left() + style::pad, int16_t(ink_top - style::ink_top(font)), col.Width() - 2 * style::pad, style::line_h(font));
}
/// « Reste » à gauche, la bobine (ou le stylo) à droite
constexpr Rect16 printing_head() {
    return printing_line(printing_column().Top() + style::pad_s, style::font_body);
}
/// Le grand nombre, et la hauteur à droite sur la même ligne de base
constexpr Rect16 printing_hero() {
    return printing_line(printing_head().Top() + style::ink_bottom(style::font_body) + style::pad_s, style::font_hero);
}
/// « Fin 14:32 » et « 47 % »
constexpr Rect16 printing_state() {
    return printing_line(printing_hero().Top() + style::ink_bottom(style::font_hero) + style::pad_s, style::font_value);
}
static_assert(printing_state().Top() + style::ink_bottom(style::font_value) + style::pad_s <= printing_column().Top() + printing_column().Height());
/// La bobine en cours (ou la pastille du stylo), au bout de la première ligne
constexpr Rect16 printing_spool() {
    return layout::centered(layout::right(printing_head(), style::spool_s), style::spool_s, style::spool_s);
}

/// Le bloc d'une cible (Tag, dès tag_speed) ; pen : « Appui » prend aussi la place de Live Z, sinon un trou dans la grille
constexpr Rect16 printing_button(uint8_t tag, bool pen = false) {
    const Rect16 cell = layout::cell(printing_actions(), 3, printing_rows, uint8_t(tag - PrintingModel::tag_speed), style::gap_s);
    return pen && tag == PrintingModel::tag_adjust ? layout::join(cell, printing_button(PrintingModel::tag_live_z)) : cell;
}
static_assert(printing_button(PrintingModel::tag_adjust, true) == layout::after(layout::top(printing_actions(), style::h_button), printing_button(PrintingModel::tag_speed).Width(), style::gap_s));

/// Le contenu (l'en-tête et les onglets sont des fenêtres de l'écran)
void draw_printing(ui::Canvas &c, const PrintingModel &m);

} // namespace od3d
