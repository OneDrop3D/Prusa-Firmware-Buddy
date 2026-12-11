/// @file
#include "page_spool_calib_od3d.hpp"

#include <img_resources.hpp>

namespace od3d {

void draw_spool_calib(ui::Canvas &c, const SpoolCalibModel &m) {
    namespace p = spool_calib_page;
    using T = SpoolCalibModel::Tag;
    c.background(ui::Ground::page);

    // Carte : deux valeurs (étiquette au-dessus, valeur dessous), puis la limite en vigueur ou la matière
    if (c.touches(p::card)) {
        ui::body(c, p::card, ui::skin(ui::Look::card, {}, c.ground()));
        const int16_t lh = style::line_h(style::font_body), vh = style::line_h(style::font_title);
        Rect16 r = layout::inset(p::card, style::pad_s);
        const auto line = [&](ui::Text text, style::FontRole f, Color fg) {
            const int16_t h = f == style::font_body ? lh : vh;
            ui::label(c, Rect16(int16_t(r.Left() + style::gap_s), r.Top(), uint16_t(r.Width() - style::gap_s), h), text, f, fg);
            r = layout::below(r, h, 0);
        };
        line(ui::tr(N_("Max flow")), style::font_body, style::text_muted);
        line(ui::raw(m.flow.data()), style::font_title, m.has_flow ? style::text_strong : style::text_faint);
        line(ui::tr(N_("Min. temperature")), style::font_body, style::text_muted);
        line(ui::raw(m.temperature.data()), style::font_title, m.has_temperature ? style::text_strong : style::text_faint);
        line(ui::raw(m.line.data()), style::font_body, m.limit ? style::accent : style::text_muted);
    }

    // Puits de la courbe : son titre et l'étendue des paliers ; la courbe est une fenêtre directe de l'écran
    ui::panel(c, p::well, { .title = m.curve_title, .note = m.curve_title.empty() ? ui::Text {} : ui::raw(m.range.data()), .look = ui::Look::well });
    if (m.curve_title.empty()) {
        ui::label(c, p::curve, ui::tr(N_("No force curve yet")), style::font_body, style::text_muted, Align_t::Center());
    }

    ui::button(c, p::button(T::tag_limit), { .label = m.limit_on ? ui::tr(N_("Flow limit: on")) : ui::tr(N_("Flow limit: off")), .look = m.limit_on ? ui::Look::selected : ui::Look::raised },
        ui::state(m.chrome.focus, T::tag_limit, m.enabled[T::tag_limit]));
    ui::button(c, p::button(T::tag_csv), { .label = m.csv_on ? ui::tr(N_("USB curves: on")) : ui::tr(N_("USB curves: off")), .look = m.csv_on ? ui::Look::selected : ui::Look::raised },
        ui::state(m.chrome.focus, T::tag_csv, m.enabled[T::tag_csv]));

    ui::note(c, layout::note(SpoolCalibModel::note_lines), ui::raw(m.note.data()), style::Tone::neutral, SpoolCalibModel::note_lines);

    ui::button(c, p::button(T::tag_flow), { .label = ui::tr(N_("Max flow")), .look = ui::Look::primary }, ui::state(m.chrome.focus, T::tag_flow, m.enabled[T::tag_flow]));
    ui::button(c, p::button(T::tag_temp), { .label = ui::tr(N_("Min. temp.")) }, ui::state(m.chrome.focus, T::tag_temp, m.enabled[T::tag_temp]));
    ui::button(c, p::button(T::tag_second), { .label = m.cancels ? ui::tr(N_("Cancel")) : ui::tr(N_("Clear")), .icon = m.cancels ? &img::cancel_16x16 : nullptr, .look = ui::Look::outline },
        ui::state(m.chrome.focus, T::tag_second, m.enabled[T::tag_second]));
}

} // namespace od3d
