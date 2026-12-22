/// @file
/// OneDrop3D (mode stylo, PLAN_2026-12-10_stylo.md §2 et §6, fiche T129) : le guide du mode stylo en page.
/// - Guide : un schéma à gauche (vue de dessus du plateau et de la base, stylo vu de côté, porte), le texte à droite
///   (marqueur, titre gras, consigne, valeur en direct ou réglages du calage), puis le pied de 3 boutons : le principal
///   en bas à gauche (sur deux colonnes s'il est seul), le second, « Arrêter » à droite.
/// - Calage X/Y à la main (E7) : la croix de « Déplacer » (page_move_od3d.hpp), le rond au milieu, la colonne Z, la
///   force et les pas ; calage Z à la main (E8) : la poche vue de côté à la place de la croix.
/// L'écran (screen_stylo_od3d.hpp) traduit les textes et les coupe en titre et consigne (split()), remplit le modèle et
/// pose une cible par bouton (target()).
#pragma once

#include "layout_od3d.hpp"
#include "page_move_od3d.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>
#include <feature/od3d/stylo_od3d.hpp>
#include <optional>
#include <span>

namespace od3d {

struct StyloModel {
    enum class Layout : uint8_t {
        guide,
        cross, ///< E7 : croix, colonne Z, force, pas
        depth, ///< E8 : la poche vue de côté, colonne Z, force, pas
    };
    /// Le schéma : vue de dessus du plateau (vide ; base et feuille ; feuille, rond ou poche en évidence), stylo vu de
    /// côté (dépassement ; à retirer ; glissé dans la bague jusqu'à la tôle : gravity ; sa pointe en évidence, ou poussée
    /// vers le haut : tip, push), la buse sans stylo, poche vue de côté (E8), porte ouverte ou fermée, tête qui se déplace
    enum class Pic : uint8_t { none, bed, base, sheet, disc, pocket, pen, pen_out, plate, door_open, door_closed, gravity, bed_out, tip, push, nozzle, moving };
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
    const char *title = ""; ///< coupés en lignes au dessin
    const char *text = "";
    ui::Text force {}; ///< « 12 g » : la carte « Force » ; vide : pas de carte
    const char *z = ""; ///< « Z 21.3 » (calages à la main)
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

    /// Ce que montre une étape : texte (msgid), boutons (msgid, nullptr : pas de bouton), schéma, ton
    struct Contenu {
        const char *texte = "";
        const char *principal = nullptr;
        const char *second = nullptr; ///< sans principal (calage automatique) : à sa place, en contour
        M::Pic pic = M::Pic::none;
        style::Tone tone = style::Tone::neutral; ///< icône devant le titre, et ce que le schéma montre en défaut
        M::Layout layout = M::Layout::guide;
        bool arret = true; ///< « Arrêter » (l'impression)
        bool force = false; ///< force sur la pointe, en direct (calages)
        bool attente = false; ///< l'anneau tourne
    };

    /// L'étape v ; porte_inconnue : pas de capteur de porte, l'utilisateur confirme qu'elle est ouverte
    Contenu contenu(const stylo::Vue &v, stylo::Mode mode, bool porte_inconnue);
    /// Le texte de l'étape v, traduit, avec ses nombres (formatted() les lit dans l'ordre des % du texte traduit : jamais
    /// plus de nombres que de %)
    void format(const Contenu &c, const stylo::Vue &v, const char *nom, std::span<char> full);
    /// L'étape v dans le modèle : disposition, schéma, marqueur, bandeau, boutons (pas ses textes) ; trace : le fichier trace
    void fill(M &m, const Contenu &c, const stylo::Vue &v, bool trace);
    /// La carte « Pression » : « 23 g », et « 23 / 40 g » quand il faut pousser jusque-là (test du capteur)
    void pressure(const stylo::Vue &v, std::span<char> out);
    /// Le titre de l'en-tête, m rempli : « Stylo 2 sur 4 » dès qu'il y en a plusieurs, sinon « Mode stylo »
    void head(const M &m, const stylo::Vue &v, std::span<char> out);

    /// Pas d'onglets : le pied, plus haut (mains prises), et sous lui le bandeau « Plateau, Stylo, Réglage, Tracé »
    inline constexpr Rect16 area = Rect16::fromLTRB(0, style::page_area.Top(), style::screen_w, style::screen_h);
    inline constexpr Rect16 low = Rect16::fromLTRB(style::page.Left(), layout::footer.Top(), int16_t(style::page.Left() + style::page.Width()), style::screen_h - style::margin);
    inline constexpr Rect16 foot_row = layout::top(low, style::h_button_l);
    inline constexpr Rect16 path = layout::bottom(low, style::h_chip);
    static_assert(foot_row.Bottom() < path.Top());

    inline constexpr Rect16 body = move::body; ///< au-dessus du pied
    inline constexpr Rect16 pic = layout::share(body, { 4, 5 }, 0);
    inline constexpr Rect16 side = layout::share(body, { 4, 5 }, 1);
    /// Calages à la main : la croix de « Déplacer » (ou la poche), sa colonne Z, puis le texte, la force et les pas
    inline constexpr Rect16 square = move::cross;
    inline constexpr Rect16 hand_side = layout::after(move::columns, move::column(0).Width());
    inline constexpr Rect16 steps_row = layout::bottom(hand_side, style::h_button_s);
    inline constexpr Rect16 hand_force = layout::bottom(layout::above(hand_side, style::h_button_s), style::h_button);
    /// E6 : le mode de calage, puis la rangée « - Seuil 30 g + » (calage à la main : le mode seul, en bas)
    inline constexpr Rect16 threshold_row = layout::bottom(side, style::h_button_s);
    constexpr Rect16 mode(const M &m) {
        return m.sensor ? layout::bottom(layout::above(side, style::h_button_s, style::gap_s), style::h_button_s) : threshold_row;
    }
    inline constexpr Rect16 less = layout::left(threshold_row, style::h_button_s);
    inline constexpr Rect16 more = layout::right(threshold_row, style::h_button_s);
    inline constexpr Rect16 threshold = layout::after(layout::before(threshold_row, style::h_button_s), style::h_button_s);

    constexpr Rect16 step(uint8_t i) {
        return layout::column(steps_row, 3, i, style::gap_s);
    }

    /// La colonne du texte, et ce qui est sous lui
    constexpr Rect16 column(const M &m) {
        return m.layout != M::Layout::guide ? hand_side : m.pic == M::Pic::none ? body : side;
    }
    constexpr int16_t under_text(const M &m) {
        return m.layout != M::Layout::guide ? style::h_button_s + style::gap + style::h_button
            : m.settings                    ? (m.sensor ? 2 * style::h_button_s + style::gap_s : style::h_button_s)
            : !m.force.empty()              ? style::h_button
                                            : 0;
    }
    /// Le marqueur, le titre et la consigne
    constexpr Rect16 text_zone(const M &m) {
        return under_text(m) ? layout::above(column(m), under_text(m)) : column(m);
    }
    /// Le marqueur : une icône sur la première ligne du titre
    constexpr Rect16 marker(const M &m) {
        const Rect16 t = text_zone(m);
        return Rect16(t.Left(), t.Top(), style::icon, style::line_h(style::font_title));
    }
    /// Titre et consigne, à droite du marqueur s'il y en a un
    constexpr Rect16 lines_zone(const M &m) {
        return m.marker == M::Marker::none ? text_zone(m) : layout::after(text_zone(m), style::icon, style::gap_s);
    }
    /// La carte « Force » (guide : sous le texte)
    constexpr Rect16 force(const M &m) {
        return m.layout != M::Layout::guide ? hand_force : layout::bottom(column(m), style::h_button);
    }

    /// Le bouton i du pied : le principal prend aussi la colonne du second quand il n'y en a pas ; sans « Arrêter », toute la
    /// largeur est pour eux
    constexpr Rect16 foot(const M &m, uint8_t i) {
        const bool wide = m.buttons[1].label.empty();
        if (m.buttons[2].label.empty() && i < 2) {
            return layout::column(foot_row, wide ? 1 : 2, wide ? 0 : i);
        }
        return wide && i == 0 ? layout::join(layout::column(foot_row, 3, 0), layout::column(foot_row, 3, 1)) : layout::column(foot_row, 3, i);
    }

    /// Corps de la cible tag
    constexpr Rect16 target(const M &m, uint8_t tag) {
        constexpr uint8_t cells[] = { 1, 3, 5, 7 }; // Y+, X-, X+, Y- dans la croix de « Déplacer »
        return tag < M::tag_bed_up ? move::cross_key(cells[tag])
            : tag < M::tag_step0   ? move::column_key(0, tag - M::tag_bed_up)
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
    /// (le reste) ; la page les coupe en lignes au dessin (ui::paragraph)
    void split(const char *full, std::span<char> title, std::span<char> text);

    /// Le pictogramme d'un stylo couché, au milieu de r, capuchon de sa couleur (nullopt : neutre) : l'image d'un fichier
    /// stylo sans vignette (écran Impression, « Avant l'impression »)
    void picto(ui::Canvas &c, Rect16 r, std::optional<Color> colour);

} // namespace stylo_page

void draw_stylo(ui::Canvas &c, const StyloModel &m);

} // namespace od3d
