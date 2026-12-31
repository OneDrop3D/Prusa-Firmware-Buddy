/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.11, fiche T107) : les calibrations et l'assistant en pages, au
/// gabarit « écran de mesure » (§3.9) : le corps (panneaux de valeurs, puits des courbes), une note de 1 à 3 lignes,
/// puis le pied de 1 à 3 boutons. Le bouton de gauche lance la mesure et devient « Annuler » pendant qu'elle tourne.
/// Chaque écran (screen_*_od3d.cpp) lit l'imprimante, met en forme ses textes (tampons du modèle), pose ses cibles (ui::Zone : les boutons du pied d'abord, tag_foot + i, puis celles du corps, tag_body + i)
/// et garde ses courbes en fenêtres directes posées dans chart_area() de leur puits (la page peint le puits, son titre
/// et ses légendes).
#pragma once

#include "layout_od3d.hpp"
#include "style_od3d.hpp"
#include "text_od3d.hpp"
#include "ui_od3d.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <img_resources.hpp>
#include <optional>
#include <span>

namespace od3d {

// ---- Commun ----

/// Numéros des cibles : les boutons du pied (tag_foot + colonne), puis celles du corps (tag_body + i)
inline constexpr uint8_t tag_foot = 0;
inline constexpr uint8_t tag_body = 3;

/// Le bas d'un écran de mesure : la note et le pied
struct MeasureFoot {
    /// Avec un ton : le verdict, '\n', le chiffre et le geste (la page coupe les lignes)
    ui::Text note {};
    style::Tone tone = style::Tone::neutral; ///< ok : réussi ; warning : refusé, à refaire ; danger : échec
    bool busy = false; ///< une mesure tourne : l'anneau et la barre d'avancement à la place de l'icône du ton
    int8_t percent = -1; ///< avancement ; -1 : inconnu, l'anneau tourne
    uint8_t lines = 2; ///< lignes de la note (1 à 3) : fixées par l'écran
    std::array<ui::ButtonSpec, 3> buttons {}; ///< colonnes du pied ; un libellé vide : pas de bouton
    uint8_t enabled = 0b111; ///< bit i : le bouton i est actif
    uint8_t next = 0; ///< bouton de la suite logique : actif, il devient l'action principale à la place du bouton 0
};

/// Minutes qui restent d'une mesure de total minutes (calib_registry), arrondies vers le haut
constexpr int minutes_to_go(uint8_t total, uint8_t percent) {
    const int todo = percent < 100 ? 100 - percent : 1;
    return (total * todo + 99) / 100;
}

/// L'action d'un écran de mesure, en colonne 0 : primary, qui devient « Annuler » (outline) pendant la mesure
ui::ButtonSpec action_button(bool busy, const char *msgid, const img::Resource *icon);

/// Un puits : corps, titre, plage calée à droite, puis les légendes dessous (sur la première ligne s'il n'y a qu'elles)
void well(ui::Canvas &c, Rect16 r, ui::Text title, ui::Text range, std::span<const ui::Legend> legend = {});

/// t coupé à la largeur de r, en font_body, ses lignes (ce que r en tient au plus) au milieu de la hauteur de r ; soft : la couleur
/// après le premier '\n'
void centred_text(ui::Canvas &c, Rect16 r, ui::Text t, Color fg, Align_t align = Align_t::LeftCenter(), std::optional<Color> soft = std::nullopt);

/// La note et le pied
void draw_foot(ui::Canvas &c, const MeasureFoot &f, const ui::Chrome &chrome);

/// Le bouton i du pied quand il a les boutons has (un bit par colonne) : la rangée est toujours pleine. Seul, il la prend toute ; à
/// deux, une moitié chacun, sous les deux moitiés du corps ; l'action reste à gauche, le repli à droite
inline constexpr uint8_t all_buttons = 0b111;
constexpr Rect16 foot_button(uint8_t i, uint8_t has = all_buttons, Rect16 row = layout::footer, int16_t gap = style::gap) {
    return layout::column(row, uint8_t(std::popcount(has)), uint8_t(std::popcount(uint8_t(has & ((1u << i) - 1)))), gap);
}
/// has d'après les libellés ; pendant une mesure, l'action est toujours là
uint8_t foot_has(const MeasureFoot &f);
Rect16 foot_button(const MeasureFoot &f, uint8_t i);

/// Le corps d'une mesure, au-dessus d'une note de lines lignes : gap_s de moins que layout::body, pour l'air autour de la note
constexpr Rect16 measure_body(uint8_t lines) {
    return layout::above(layout::body(lines), 0, style::gap_s);
}
/// Ses deux moitiés : les valeurs à gauche (0), la courbe à droite (1)
constexpr Rect16 half(uint8_t lines, uint8_t i) {
    return layout::column(measure_body(lines), 2, i);
}

/// La place de la note, du corps au pied (à recomposer quand elle change)
constexpr Rect16 note_slot(uint8_t lines) {
    return layout::above(layout::below(style::page, measure_body(lines).Height(), 0), style::h_button, 0);
}
/// La note : son texte, coupé en lignes de note_w points, au milieu de sa place ; bar : la barre d'avancement sous lui
Rect16 note_rect(const char *text, uint8_t lines, bool bar = false);
/// Une note, à cette place (ui::raw) : de son ton, et en texte doux après le premier '\n' (le verdict, puis le geste) ; busy : l'anneau
/// (percent < 0 : il tourne, position spin) et la barre
void draw_note(ui::Canvas &c, const char *text, uint8_t lines, style::Tone tone, bool busy = false, int8_t percent = -1, uint8_t spin = 0);
/// L'anneau de la note (à recomposer seul quand il tourne)
Rect16 note_ring(const MeasureFoot &f);

/// Largeur d'une ligne de note (à droite de l'icône)
inline constexpr int16_t note_w = style::page.Width() - layout::text_indent - style::pad;

/// La place d'une courbe ou de barres dans un puits : sous la ligne de son titre, à pad des côtés et pad_s du bas
constexpr Rect16 chart_area(Rect16 well) {
    const Rect16 head = ui::panel_head(well);
    return Rect16::fromLTRB(head.Left(), head.Top() + head.Height() + style::gap_s, head.Left() + head.Width(), well.Top() + well.Height() - style::pad_s);
}

/// La 2e ligne d'un puits, sous son titre : ses légendes
constexpr Rect16 second_head(Rect16 well) {
    const Rect16 head = ui::panel_head(well);
    return Rect16(head.Left(), head.Top() + head.Height(), head.Width(), head.Height());
}
/// La courbe ou les barres sous cette 2e ligne
constexpr Rect16 low_chart_area(Rect16 well) {
    return layout::below(chart_area(well), second_head(well).Height(), 0);
}

/// Barres d'un puits, dessinées par la page : hauteur en % de chart, ton (neutral : pas encore mesurée)
struct BarSpec {
    uint8_t percent = 0; ///< 0 à 100 (l'écran le borne)
    style::Tone tone = style::Tone::neutral;
};

// ---- Réponse du ventilateur ----

struct FanModel {
    ui::Chrome chrome = ui::no_chrome;
    ui::Text rise {}, lead {}, rpm {}, range {};
    bool curve = false; ///< une courbe : sinon le puits dit à quoi sert la mesure (de même plus bas)
    MeasureFoot foot {};
};
inline constexpr uint8_t fan_lines = 3;
constexpr Rect16 fan_values() {
    return half(fan_lines, 0);
}
constexpr Rect16 fan_well() {
    return half(fan_lines, 1);
}
/// La courbe (fenêtre directe)
constexpr Rect16 fan_curve() {
    return low_chart_area(fan_well());
}
void draw_fan(ui::Canvas &c, const FanModel &m);

// ---- Amortissement ----

struct DampingModel {
    ui::Chrome chrome = ui::no_chrome;
    std::array<ui::ValueSpec, 2> axes {}; ///< X, Y (le carré de légende : la couleur de la courbe)
    std::array<bool, 2> measured {}; ///< faux : rien de mesuré sur cet axe (éteint)
    ui::Text range {};
    bool curve = false;
    MeasureFoot foot {};
};
inline constexpr uint8_t damping_lines = 3;
constexpr Rect16 damping_values() {
    return half(damping_lines, 0);
}
constexpr Rect16 damping_well() {
    return half(damping_lines, 1);
}
constexpr Rect16 damping_curves() {
    return chart_area(damping_well());
}
void draw_damping(ui::Canvas &c, const DampingModel &m);

// ---- Dilatation de la buse ----

struct ExpansionModel {
    ui::Chrome chrome = ui::no_chrome;
    ui::ValueSpec slope {}; ///< titre (mesurée, modèle de Prusa, gardée), pente, celle de Prusa dessous
    ui::Text at_250 {}, spread {}; ///< écart à 250 °C ; hystérésis ou dispersion ; tampons vides : la pente seule
    bool curve = false;
    MeasureFoot foot {};
};
inline constexpr uint8_t expansion_lines = 3;
/// Axe des températures du graphique [°C] (les paliers 170, 215 et 260 sont marqués dessous)
inline constexpr float expansion_t0 = 160.f, expansion_t1 = 270.f;
constexpr Rect16 expansion_panel() {
    return half(expansion_lines, 0);
}
constexpr Rect16 expansion_well() {
    return half(expansion_lines, 1);
}
/// Le graphique (fenêtre directe), au-dessus de la ligne des températures
constexpr Rect16 expansion_chart() {
    return layout::above(chart_area(expansion_well()), style::line_h(style::font_body), 0);
}
void draw_expansion(ui::Canvas &c, const ExpansionModel &m);

// ---- Accélération du filament ----

struct EJumpModel {
    static constexpr size_t max_bars = 16;
    ui::Chrome chrome = ui::no_chrome;
    std::array<ui::ValueSpec, 3> values {}; ///< saut sûr, accélération du filament, accélération de ligne
    bool measured = false; ///< faux : les accélérations sont celles de Prusa (éteintes)
    ui::Text range {};
    std::array<BarSpec, max_bars> bars {};
    uint8_t bar_count = 0;
    bool stepped = false; ///< au moins un palier fait : la légende des couleurs
    int8_t saved = -1; ///< saut gardé, en % de la hauteur (0 à 100) ; -1 : aucun
    MeasureFoot foot {};
};
inline constexpr uint8_t e_jump_lines = 3;
constexpr Rect16 e_jump_panel() {
    return half(e_jump_lines, 0);
}
constexpr Rect16 e_jump_well() {
    return half(e_jump_lines, 1);
}
void draw_e_jump(ui::Canvas &c, const EJumpModel &m);

// ---- Vitesses critiques ----

struct SpeedModel {
    static constexpr size_t max_bars = 40;
    ui::Chrome chrome = ui::no_chrome;
    struct Axis {
        ui::Text title {}, note {};
        style::Tone note_tone = style::Tone::neutral;
        std::array<BarSpec, max_bars> bars {};
    };
    std::array<Axis, 2> axes {};
    uint8_t bar_count = 0;
    bool curve = false;
    MeasureFoot foot {};
};
inline constexpr uint8_t speed_lines = 3;
constexpr Rect16 speed_well(uint8_t axis) {
    return half(speed_lines, axis);
}
void draw_speed(ui::Canvas &c, const SpeedModel &m);

// ---- Modèle thermique (MPC) ----

struct MpcModel {
    ui::Chrome chrome = ui::no_chrome;
    ui::Text temp {};
    std::array<ui::StepSpec, 4> steps {};
    MeasureFoot foot {};
};
inline constexpr uint8_t mpc_lines = 3;
constexpr Rect16 mpc_panel() {
    return measure_body(mpc_lines);
}
void draw_mpc(ui::Canvas &c, const MpcModel &m);

// ---- Essai de la sécurité collision ----

struct HitModel {
    ui::Chrome chrome = ui::no_chrome;
    ui::Text info {}; ///< la consigne, en haut (3 lignes)
    std::array<ui::ValueSpec, 3> values {}; ///< force (et seuil), chocs, temps restant
    MeasureFoot foot {}; ///< la note : le bilan
};
inline constexpr uint8_t hit_info_lines = 3;
inline constexpr uint8_t hit_lines = 3;
constexpr Rect16 hit_card() {
    return layout::below(measure_body(hit_lines), hit_info_lines * style::line_h(style::font_body), style::gap_s);
}
void draw_hit(ui::Canvas &c, const HitModel &m);

// ---- Avance de pression (PA) d'une bobine ----

struct PaModel {
    enum : uint8_t { tag_wins = tag_body,
        tag_pattern,
        tag_lines };
    ui::Chrome chrome = ui::no_chrome;
    ui::ValueSpec value {}; ///< la bobine, son K (ou « À mesurer ») et la confiance
    bool lit = false; ///< faux : « Non mesuré », éteint
    ui::Text alert {}; ///< dessous, « Avance trancheur » ; un tampon vide : rien
    ui::Text k {}; ///< le K de la courbe
    ui::Text ends {}; ///< dessous, le K qu'il faudrait au départ seul et à l'arrêt seul
    bool curve = false; ///< une courbe de force
    std::array<ui::ButtonSpec, 3> toggles {}; ///< PA de l'imprimante, motif, meilleure ligne
    uint8_t toggles_enabled = 0b111;
    MeasureFoot foot {};
};
inline constexpr uint8_t pa_lines = 2;
/// Le haut du corps (valeurs, courbe) et la rangée des bascules
constexpr Rect16 pa_toggles() {
    return layout::bottom(measure_body(pa_lines), style::h_button_s);
}
/// La dernière est la colonne du bouton dessous ; l'interrupteur prend la place de « Avance mesurée », l'essai le reste
constexpr Rect16 pa_toggle(uint8_t i) {
    constexpr int16_t switch_w = text::width("Avance mesur\xC3\xA9"
                                             "e")
        + style::toggle_w + 3 * style::pad_s;
    const Rect16 last = layout::column(pa_toggles(), 3, 2), first = layout::before(pa_toggles(), last.Width());
    return i == 0 ? layout::left(first, switch_w) : i == 1 ? layout::after(first, switch_w)
                                                           : last;
}
constexpr Rect16 pa_panel() {
    return layout::left(layout::above(measure_body(pa_lines), style::h_button_s), pa_toggle(0).Width());
}
constexpr Rect16 pa_well() {
    return layout::after(layout::above(measure_body(pa_lines), style::h_button_s), pa_panel().Width());
}
constexpr Rect16 pa_curve() {
    return low_chart_area(pa_well());
}
void draw_pa(ui::Canvas &c, const PaModel &m);

// ---- Meilleure ligne du PA ----

struct PaLinesModel {
    static constexpr uint8_t max_lines = 15;
    ui::Chrome chrome = ui::no_chrome;
    ui::Text help {};
    std::array<ui::Text, max_lines> lines {}; ///< « 3\nK 0.0350 » (ui::raw)
    uint8_t count = 0;
    uint8_t saved = 0xff; ///< la ligne du K enregistré (selected)
};
inline constexpr uint8_t pa_help_lines = 3;
/// La ligne i, par rangées de 5 : chaque rangée finit au trait long du motif (5, 10, 15)
constexpr Rect16 pa_line(uint8_t i) {
    return layout::cell(layout::below(style::page, pa_help_lines * style::line_h(style::font_body)), 5, 3, i);
}
static_assert(pa_line(0).Height() >= style::h_row + style::ring && pa_line(0).Width() - 2 * style::pad_s >= text::width("K 0.0350"), "une ligne se touche au doigt : 44 px, 8 mm");
void draw_pa_lines(ui::Canvas &c, const PaLinesModel &m);

// ---- Assistant de calibration ----

struct AssistantModel {
    /// Cases d'une page : 2 colonnes de 3, assez hautes pour un nom en clair et, dessous, à quoi il sert ou où il en est
    static constexpr uint8_t cells = 6;
    /// Une forme par état : la couleur seule ne disait rien (22/12). none : test sans objet ici ; manual : ouvre son écran
    enum class Mark : uint8_t { todo,
        running,
        done,
        failed,
        skipped,
        manual,
        none }; ///< les cinq premiers : ui::StepSpec::Mark
    struct Tile {
        ui::Text name {}, sub {};
        Mark mark = Mark::none;
        bool checked = false; ///< proposition : sera fait (aspect selected, DESIGN-1)
        bool operator==(const Tile &) const = default;
    };
    ui::Chrome chrome = ui::no_chrome;
    ui::Text title {}; ///< consigne : le geste, en gras
    ui::Text info {}; ///< les lignes au-dessus des tuiles (assistant_info_lines), ou le reste de la consigne
    style::Tone tone = style::Tone::neutral; ///< consigne : warning si quelque chose n'a pas marché
    bool wide = false; ///< la consigne sur toute la hauteur, sans tuiles
    uint8_t title_lines = 1; ///< consigne
    std::array<Tile, cells> tiles {}; ///< les tests de la page
    uint8_t tile_count = 0;
    uint8_t page = 0, pages = 1;
    /// Ses boutons. Pendant la série (busy), à la place du premier : sa note (« Test 3 sur 5 », le temps qui reste) sur son
    /// avancement ; sinon la note est info
    MeasureFoot foot {};
};
/// Consigne : lignes de son titre au plus
inline constexpr uint8_t assistant_title_lines = 2;
/// Le nombre de pages pour count tests
constexpr uint8_t assistant_pages(size_t count) {
    return uint8_t(std::max<size_t>(1, (count + AssistantModel::cells - 1) / AssistantModel::cells));
}
/// Lignes au-dessus des cases : ce qui sera fait, ou ce que fait l'imprimante (CALIB-10) ; s'il n'y a qu'une page, ce qu'elle attend de vous
constexpr uint8_t assistant_info_lines(uint8_t pages) {
    return pages > 1 ? 1 : 2;
}
/// La case i d'une page de count tests ; seule sur sa rangée, la dernière la prend toute
constexpr Rect16 assistant_tile(uint8_t i, uint8_t count, uint8_t pages) {
    const uint8_t rows = pages > 1 ? AssistantModel::cells / 2 : uint8_t(std::max(1, (count + 1) / 2));
    const Rect16 area = layout::below(layout::body(0), int16_t(assistant_info_lines(pages) * style::line_h(style::font_body)), style::gap_s);
    const Rect16 row = layout::row(layout::top(area, int16_t(rows * (style::h_tile_l + style::gap_s) - style::gap_s)), rows, i / 2, style::gap_s);
    return i % 2 == 0 && i + 1 == count ? row : layout::column(row, 2, i % 2, style::gap_s);
}
static_assert(assistant_tile(AssistantModel::cells - 1, AssistantModel::cells, 1).Height() >= style::h_button, "deux lignes dans une case, et elle se touche au doigt");
/// La place du texte d'une case, avant son repère
constexpr Rect16 assistant_text(Rect16 tile) {
    return layout::before(layout::after(tile, style::pad, 0), style::pad + style::icon, style::pad_s);
}
/// « 1/3 » tourne la page, à droite du pied : après les trois boutons
inline constexpr uint8_t assistant_turn = 3;
/// Le bouton i du pied (tag_foot + i ; assistant_turn : tag_body + cells)
Rect16 assistant_button(const AssistantModel &m, uint8_t i);
void draw_assistant(ui::Canvas &c, const AssistantModel &m);

} // namespace od3d
