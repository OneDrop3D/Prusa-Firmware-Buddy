/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.10, fiche T106) : « Emplacement n · Débit, temp. » en page, au
/// gabarit « écran de mesure » (doc/od3d/STYLE.md §7) : la carte des valeurs (débit maximal, température minimale,
/// limite ou matière) et le puits de la courbe de force, les deux bascules (limite au débit mesuré, courbes sur la clé),
/// la note, le pied « Débit max », « Temp. min », « Effacer » (« Annuler » pendant la mesure). La courbe est une fenêtre
/// directe de l'écran (screen_spool_calib_od3d.hpp), posée dans le puits (spool_calib_page::curve).
#pragma once

#include "layout_od3d.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>

namespace od3d {

struct SpoolCalibModel {
    /// Dans l'ordre de la molette
    enum Tag : uint8_t { tag_limit, tag_csv, tag_flow, tag_temp, tag_second, tag_count };
    static constexpr uint8_t note_lines = 2;

    ui::Chrome chrome {}; ///< chrome.focus : le bouton ciblé (Tag)
    std::array<char, 20> flow {}, temperature {}; ///< « 18.5 mm3/s », « <=180° », « - »
    bool has_flow = false, has_temperature = false; ///< sinon la valeur est éteinte
    std::array<char, 32> line {}; ///< « Limite : 18.5 mm3/s » (accent) ou le nom de la bobine
    bool limit = false; ///< line est la limite en vigueur
    ui::Text curve_title {}; ///< « Force/débit », « Force/temp. » ; vide : pas de courbe
    std::array<char, 20> range {}; ///< « 2-30 mm3/s »
    bool limit_on = false, csv_on = false; ///< les deux bascules
    bool cancels = false; ///< le 3e bouton est « Annuler » (mesure en cours), sinon « Effacer »
    std::array<char, 96> note {}; ///< coupée en lignes par l'écran (measure::wrap)
    std::array<bool, tag_count> enabled {};
};

namespace spool_calib_page {
    inline constexpr Rect16 body = layout::body(SpoolCalibModel::note_lines);
    inline constexpr Rect16 toggles = layout::bottom(body, style::h_button_s);
    inline constexpr Rect16 top = layout::above(body, style::h_button_s);
    inline constexpr Rect16 card = layout::share(top, { 4, 5 }, 0);
    inline constexpr Rect16 well = layout::share(top, { 4, 5 }, 1);
    /// L'intérieur du puits, sous son titre (comme ui::panel) : la fenêtre directe de la courbe
    inline constexpr Rect16 curve = Rect16::fromLTRB(well.Left() + style::pad, ui::panel_head(well).Top() + style::line_h(style::font_body) + style::gap_s,
        well.Left() + well.Width() - style::pad, well.Top() + well.Height() - style::pad);

    /// Corps du bouton tag
    constexpr Rect16 button(uint8_t tag) {
        return tag < SpoolCalibModel::tag_flow ? layout::column(toggles, 2, tag) : layout::footer_button(uint8_t(tag - SpoolCalibModel::tag_flow));
    }
} // namespace spool_calib_page

/// Le contenu ; dans le puits, « Pas encore de courbe » quand curve_title est vide (sinon la fenêtre directe la peint)
void draw_spool_calib(ui::Canvas &c, const SpoolCalibModel &m);

} // namespace od3d
