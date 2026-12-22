/// @file
#include "page_spool_calib_od3d.hpp"
#include "page_calibrations_od3d.hpp" // action_button (DESIGN-32)

#include <img_resources.hpp>

namespace od3d {

void draw_spool_calib(ui::Canvas &c, const SpoolCalibModel &m) {
    namespace p = spool_calib_page;
    using T = SpoolCalibModel::Tag;
    c.background(ui::Ground::page);

    // Carte : la valeur sous son étiquette, puis l'emplacement et la matière
    if (c.touches(p::card)) {
        ui::body(c, p::card, ui::skin(ui::Look::card, {}, c.ground()));
        const int16_t lh = style::line_h(style::font_body), vh = style::line_h(style::font_title);
        Rect16 r = layout::inset(p::card, style::pad_s);
        const auto line = [&](ui::Text text, style::FontRole f, Color fg) {
            const int16_t h = f == style::font_body ? lh : vh;
            ui::label(c, Rect16(int16_t(r.Left() + style::gap_s), r.Top(), uint16_t(r.Width() - style::gap_s), h), text, f, fg);
            r = layout::below(r, h, 0);
        };
        line(ui::tr(N_("Min. temperature")), style::font_body, style::text_muted);
        line(ui::raw(m.temperature.data()), m.has_temperature ? style::font_title : style::font_body, m.has_temperature ? style::text_strong : style::text_soft);
        line(ui::raw(m.slot.data()), style::font_body, style::text_muted);
        line(ui::raw(m.line.data()), style::font_body, style::text);
        if (!m.curve_title.empty()) {
            // RG2-7 : le seuil de force et le résultat. Dans la carte : la ligne du puits est prise par son titre et sa plage
            const ui::Legend legend[] = { { style::danger, ui::tr(N_("limit")) }, { style::curve_blue, ui::tr(N_("result")) } };
            ui::legend(c, layout::bottom(layout::inset(p::card, style::pad_s), lh), legend);
        }
    }

    // Puits de la courbe : son titre et l'étendue des paliers ; la courbe est une fenêtre directe de l'écran
    well(c, p::well, m.curve_title, m.curve_title.empty() ? ui::Text {} : ui::raw(m.range.data()));
    if (m.curve_title.empty()) {
        ui::label(c, p::curve, ui::tr(N_("No force curve yet")), style::font_body, style::text_muted, Align_t::Center());
    }

    ui::button(c, p::button(T::tag_csv), { .label = ui::tr(N_("Save the curve on the USB drive")), .accessory = m.csv_on ? ui::Accessory::toggle_on : ui::Accessory::toggle_off }, // un réglage oui/non
        ui::state(m.chrome.focus, T::tag_csv, m.enabled[T::tag_csv]));

    if (m.foot.busy) {
        ui::progress_note(c, layout::note(SpoolCalibModel::note_lines), m.foot.note, m.foot.percent, m.chrome.spin, SpoolCalibModel::note_lines);
    } else {
        ui::note(c, layout::note(SpoolCalibModel::note_lines), m.foot.note, m.foot.tone, SpoolCalibModel::note_lines);
    }

    // DESIGN-32 : l'action en colonne 0, « Annuler » pendant la mesure ; « Oublier », le repli, comme l'avance PA (la question qui suit est en rouge)
    ui::button(c, p::button(T::tag_temp), action_button(m.cancels, N_("Start"), nullptr), ui::state(m.chrome.focus, T::tag_temp, m.enabled[T::tag_temp]));
    ui::button(c, p::button(T::tag_second), { .label = ui::tr(N_("Forget")), .look = ui::Look::outline }, ui::state(m.chrome.focus, T::tag_second, m.enabled[T::tag_second]));
}

} // namespace od3d
