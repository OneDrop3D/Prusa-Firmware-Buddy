/// @file
/// OneDrop3D (mode stylo, PLAN_2026-12-10_stylo.md §2 et §6, fiche T129) : le guide du mode stylo en page.
/// - Guide : un schéma à gauche (plateau et base vus de dessus, stylo vu de côté, imprimante vue de face), le texte à droite
///   (marqueur, titre gras, consigne, valeur en direct ou réglages du calage), puis le pied de 3 boutons : le principal
///   en bas à gauche (sur deux colonnes s'il est seul), le second, « Arrêter » à droite.
/// - Calage X/Y à la main (E7) : la croix de « Déplacer » (page_move_od3d.hpp), le rond au milieu, les deux touches du
///   plateau, la force et la hauteur, les pas ; calage Z à la main (E8) : la poche vue de côté à la place de la croix.
/// L'écran (screen_stylo_od3d.hpp) traduit les textes et les coupe en titre et consigne (split()), puis en lignes (even()),
/// remplit le modèle et pose une cible par bouton (target()).
#pragma once

#include "layout_od3d.hpp"
#include "page_move_od3d.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace od3d {

struct StyloModel {
    enum class Layout : uint8_t {
        guide,
        cross, ///< E7 : croix, touches du plateau, force et hauteur, pas
        depth, ///< E8 : la poche vue de côté, le reste comme E7
    };
    /// Le schéma : vue de dessus du plateau (à vider ; base et feuille ; feuille, rond ou poche en évidence), stylo vu de
    /// côté (dépassement ; à retirer ; glissé dans la bague jusqu'à la tôle : gravity ; sa pointe en évidence, ou poussée
    /// vers le haut : tip, push), la buse sans stylo, poche vue de côté (E8) ; l'imprimante de face, porte ouverte ou fermée,
    /// ou tête qui se déplace ; le porte-stylo de près, sa vis à retirer, ou sa vis contre la porte
    enum class Pic : uint8_t { none, base, sheet, disc, pocket, pen, pen_out, plate, door_open, door_closed, gravity, bed_out, tip, push, nozzle, moving, holder, screw, screw_door };
    /// Devant le titre : rien, l'icône du ton, l'anneau d'attente, la pastille du stylo
    enum class Marker : uint8_t { none, tone, spinner, pen };
    /// Où en est le travail, pour le bandeau du bas (none : hors d'un travail, pas de bandeau)
    enum class Stage : uint8_t { none, bed, pen, setting, drawing, done };
    /// Dans l'ordre de la molette : la croix, Z, les pas, les réglages du calage, puis le pied
    enum Tag : uint8_t {
        tag_y_plus, ///< dans l'ordre de la croix, du haut vers le bas, pour la molette (H12-1)
        tag_x_minus,
        tag_x_plus,
        tag_y_minus,
        tag_bed_up, ///< le plateau monte (Z machine −) : la tôle se rapproche de la pointe
        tag_bed_down,
        tag_step0, ///< + 0 à 2 : 5, 1, 0.1 mm
        tag_mode = tag_step0 + 3, ///< E6 : calage par le capteur ou à la main
        tag_less, ///< E6 : seuil du capteur
        tag_more,
        tag_foot0, ///< + 0 à 2 : principal, second, « Arrêter »
        tag_count = tag_foot0 + 3,
    };

    ui::Chrome chrome {}; ///< chrome.focus : la cible ciblée (Tag) ; chrome.spin : l'anneau
    Layout layout = Layout::guide;
    Pic pic = Pic::none;
    Marker marker = Marker::none;
    Stage stage = Stage::none;
    style::Tone tone = style::Tone::neutral; ///< le marqueur, et la partie du schéma en défaut
    Color pen {}; ///< Marker::pen : la couleur du stylo (M2021 C)
    uint8_t phase = 0; ///< la flèche du schéma avance (0 à 3)
    const char *title = ""; ///< coupés en lignes par stylo_page::even
    const char *text = "";
    ui::Text force {}; ///< « 12 g » : la carte « Pression » ; vide : pas de carte
    const char *z = ""; ///< « 21.3 mm » : la hauteur, dans la même carte (calages à la main)
    uint8_t step = 1; ///< pas choisi : 0 (5 mm), 1 (1 mm), 2 (0.1 mm)
    bool moving = false; ///< un pas en cours : les touches X, Y et du plateau, et le bouton principal attendent, grisés
    uint8_t blocked = 0; ///< touches au bout de leur course, un bit par Tag de tag_y_plus à tag_bed_down
    bool settings = false; ///< E6 : le mode de calage ; le seuil si sensor
    bool sensor = true;
    ui::Text mode {}, threshold {};
    std::array<ui::ButtonSpec, 3> buttons {}; ///< principal, second, « Arrêter » ; libellé vide : pas de bouton
};

namespace stylo_page {

    using M = StyloModel;

    /// Pas d'onglets : le pied, plus haut (mains prises), et sous lui le bandeau « Plateau, Stylo, Réglage, Tracé »
    inline constexpr Rect16 area = Rect16::fromLTRB(0, style::page_area.Top(), style::screen_w, style::screen_h);
    inline constexpr Rect16 low = Rect16::fromLTRB(style::page.Left(), layout::footer.Top(), int16_t(style::page.Left() + style::page.Width()), style::screen_h - style::margin);
    inline constexpr Rect16 path = layout::bottom(low, style::h_chip);
    /// Hors d'un travail, pas de bandeau : le pied descend à sa place, le schéma et le texte grandissent d'autant
    constexpr Rect16 foot_row(const M &m) {
        return m.stage == M::Stage::none ? layout::bottom(low, style::h_button_l) : layout::top(low, style::h_button_l);
    }
    /// Au-dessus du pied : le schéma (0) et le texte (1)
    constexpr Rect16 body(const M &m) {
        return Rect16::fromLTRB(low.Left(), style::page.Top(), int16_t(low.Left() + low.Width()), int16_t(foot_row(m).Top() - style::gap));
    }
    static_assert(body(M { .stage = M::Stage::bed }) == move::body && layout::top(low, style::h_button_l).Bottom() < path.Top());
    constexpr Rect16 half(const M &m, uint8_t i) {
        return layout::share(body(m), { 4, 5 }, i);
    }
    /// Calages à la main : la croix de « Déplacer » (ou la poche), les touches du plateau dans sa colonne Z, puis le texte, la
    /// force et la hauteur, les pas
    inline constexpr Rect16 square = move::cross;
    constexpr Rect16 pic(const M &m) {
        return m.layout == M::Layout::depth ? square : half(m, 0);
    }
    inline constexpr Rect16 hand_side = layout::after(move::columns, move::column(0).Width());
    inline constexpr Rect16 steps_row = layout::bottom(hand_side, style::h_button_s);
    inline constexpr Rect16 hand_force = layout::bottom(layout::above(hand_side, style::h_button_s), style::h_tile);
    /// E6 : le mode de calage, puis la rangée « - Seuil 30 g + » (calage à la main : le mode seul, en bas) ; toujours dans un travail
    inline constexpr Rect16 settings = layout::share(move::body, { 4, 5 }, 1);
    inline constexpr Rect16 threshold_row = layout::bottom(settings, style::h_button_s);
    constexpr Rect16 mode(const M &m) {
        return m.sensor ? layout::bottom(layout::above(settings, style::h_button_s, style::gap_s), style::h_button_s) : threshold_row;
    }
    inline constexpr Rect16 less = layout::left(threshold_row, style::h_button_s);
    inline constexpr Rect16 more = layout::right(threshold_row, style::h_button_s);
    inline constexpr Rect16 threshold = layout::after(layout::before(threshold_row, style::h_button_s), style::h_button_s);

    /// Les trois pas ; « 0.1 mm » un peu plus large
    constexpr Rect16 step(uint8_t i) {
        return layout::share(steps_row, { 5, 5, 6 }, i, style::gap_s);
    }
    static_assert(step(2).Width() - 2 * style::pad_s >= text::width("0.1 mm") && step(0).Width() - 2 * style::pad_s >= text::width("5 mm"));

    /// La colonne du texte, et ce qui est sous lui
    constexpr Rect16 column(const M &m) {
        return m.layout != M::Layout::guide ? hand_side : m.pic == M::Pic::none ? body(m) : half(m, 1);
    }
    constexpr int16_t under_text(const M &m) {
        return m.layout != M::Layout::guide ? style::h_button_s + style::gap + style::h_tile
            : m.settings                    ? (m.sensor ? 2 * style::h_button_s + style::gap_s : style::h_button_s)
            : !m.force.empty()              ? style::h_tile
                                            : 0;
    }
    /// Le marqueur, le titre et la consigne
    constexpr Rect16 text_zone(const M &m) {
        return under_text(m) ? layout::above(column(m), under_text(m)) : column(m);
    }
    /// Où vont le titre et la consigne, à droite du marqueur s'il y en a un
    constexpr Rect16 lines_zone(const M &m) {
        return m.marker == M::Marker::none ? text_zone(m) : layout::after(text_zone(m), style::icon, style::pad_s);
    }
    /// Le titre (title_lines au plus), puis la consigne : le haut du bloc et la hauteur du titre. Guide : au milieu de la hauteur,
    /// à côté du schéma ; calages à la main : en haut
    struct Words {
        int16_t top, title_h;
    };
    Words words(const M &m);
    /// Le marqueur : une icône sur la première ligne du titre
    Rect16 marker(const M &m);
    /// La carte « Pression » (guide : sous le texte) ; calages à la main : la hauteur à côté
    constexpr Rect16 force(const M &m) {
        return m.layout != M::Layout::guide ? hand_force : layout::bottom(column(m), style::h_tile);
    }

    /// Le bouton i du pied : le principal prend aussi la colonne du second quand il n'y en a pas ; sans « Arrêter », toute la
    /// largeur est pour eux
    constexpr Rect16 foot(const M &m, uint8_t i) {
        const bool wide = m.buttons[1].label.empty();
        if (m.buttons[2].label.empty() && i < 2) {
            return layout::column(foot_row(m), wide ? 1 : 2, wide ? 0 : i);
        }
        return wide && i == 0 ? layout::join(layout::column(foot_row(m), 3, 0), layout::column(foot_row(m), 3, 1)) : layout::column(foot_row(m), 3, i);
    }

    /// Corps de la cible tag
    constexpr Rect16 target(const M &m, uint8_t tag) {
        constexpr uint8_t cells[] = { 1, 3, 5, 7 }; // Y+, X-, X+, Y- dans la croix de « Déplacer »
        return tag < M::tag_bed_up ? move::cross_key(cells[tag])
            : tag < M::tag_step0   ? layout::row(move::column(0), 2, tag - M::tag_bed_up)
            : tag < M::tag_mode    ? step(tag - M::tag_step0)
            : tag == M::tag_mode   ? mode(m)
            : tag == M::tag_less   ? less
            : tag == M::tag_more   ? more
                                   : foot(m, tag - M::tag_foot0);
    }

    /// La cible répond-elle ? (calages à la main ; ailleurs, toujours)
    constexpr bool lit(const M &m, uint8_t tag) {
        return m.layout == M::Layout::guide || !(tag <= M::tag_bed_down ? m.moving || (m.blocked >> tag & 1) : tag == M::tag_foot0 && m.moving);
    }

    /// Ce que couvre la flèche du schéma dans toutes ses positions (vide : pas de flèche) : à recomposer quand elle avance
    Rect16 arrow(const M &m);

    /// Lignes du titre au plus (gras) ; la consigne prend la place qui reste dans lines_zone()
    inline constexpr uint8_t title_lines = 3;

    /// Coupe un texte traduit en titre (jusqu'au premier '\n', sinon jusqu'à la fin de la première phrase) et consigne
    /// (le reste)
    void split(const char *full, std::span<char> title, std::span<char> text);
    /// Coupe title et text en lignes, m rempli : autant que la place en demande, mais après une phrase quand c'est possible, et
    /// de longueurs proches (pas de mot seul sur la dernière)
    void even(const M &m, std::span<char> title, std::span<char> text);

    /// Le pictogramme d'un stylo couché, au milieu de r, capuchon de sa couleur (nullopt : neutre) : l'image d'un fichier
    /// stylo sans vignette (écran Impression, « Avant l'impression »)
    void picto(ui::Canvas &c, Rect16 r, std::optional<Color> colour);

} // namespace stylo_page

void draw_stylo(ui::Canvas &c, const StyloModel &m);

} // namespace od3d
