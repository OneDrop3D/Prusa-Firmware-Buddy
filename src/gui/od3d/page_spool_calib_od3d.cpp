/// @file
#include "page_spool_calib_od3d.hpp"
#include "page_calibrations_od3d.hpp" // action_button (DESIGN-32), well

#include <img_resources.hpp>

namespace od3d {

void draw_spool_calib(ui::Canvas &c, const SpoolCalibModel &m) {
    namespace p = spool_calib_page;
    using T = SpoolCalibModel::Tag;
    c.background(ui::Ground::page);

    // La bobine et sa température ; l'emplacement est dans l'en-tête, comme l'avance PA
    if (c.touches(p::card)) {
        const ui::Skin skin = ui::skin(ui::Look::card, {}, c.ground());
        ui::body(c, p::card, skin);
        ui::value_lines(c, p::card, { .label = ui::raw(m.line.data()), .value = ui::raw(m.temperature.data()), .big = true }, m.has_temperature ? skin : unmeasured(c), true);
    }

    // Puits de la courbe : son titre, l'étendue des paliers, le seuil et le résultat ; la courbe est une fenêtre directe de l'écran
    if (m.curve_title.empty()) {
        ui::panel(c, p::well, { .look = ui::Look::well });
        ui::label(c, p::well, ui::tr(N_("No force curve yet")), style::font_body, style::text_muted, Align_t::Center());
    } else {
        const ui::Legend legend[] = { { style::danger, ui::tr(N_("limit")) }, { style::curve_blue, ui::tr(N_("result")) } }; // RG2-7
        well(c, p::well, m.curve_title, ui::raw(m.range.data()), legend);
    }

    ui::button(c, p::button(T::tag_csv), { .label = ui::tr(N_("Save the curve on the USB drive")), .accessory = m.csv_on ? ui::Accessory::toggle_on : ui::Accessory::toggle_off }, // un réglage oui/non
        ui::state(m.chrome.focus, T::tag_csv, m.enabled[T::tag_csv]));

    draw_note(c, m.foot.note.chars, SpoolCalibModel::note_lines, m.foot.tone, m.foot.busy, m.foot.percent, m.chrome.spin);

    // DESIGN-32 : l'action en colonne 0, « Annuler » pendant la mesure ; « Oublier », le repli, comme l'avance PA (la question qui suit est en rouge)
    ui::button(c, p::button(T::tag_temp), action_button(m.cancels, N_("Start"), &img::print_16x16), ui::state(m.chrome.focus, T::tag_temp, m.enabled[T::tag_temp]));
    ui::button(c, p::button(T::tag_second), { .label = ui::tr(N_("Forget")), .look = ui::Look::outline }, ui::state(m.chrome.focus, T::tag_second, m.enabled[T::tag_second]));
}

} // namespace od3d
