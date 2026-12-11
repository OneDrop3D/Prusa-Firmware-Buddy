/// @file
#include "page_spool_sheet_od3d.hpp"

namespace od3d {

void draw_spool_sheet(ui::Canvas &c, const SpoolSheetModel &m) {
    const Rect16 r = ui::sheet_rect(spool_sheet::size);
    if (!c.touches(r)) {
        return;
    }
    // style-debut: en attente du socle (ui::sheet peint toujours le repère du titre ; la fiche a sa tête à la place)
    c.round(r, style::radius, style::surface, 255, MIC_TOP_LEFT | MIC_TOP_RIGHT);
    c.round(Rect16(r.Left() + (r.Width() - 36) / 2, r.Top() + 5, 36, 4), style::pill(4), style::handle);
    // style-fin

    const Rect16 id = spool_sheet::identity;
    const point_i16_t at { int16_t(id.Left() + style::ring), id.Top() };
    c.spool(at, m.look, style::spool_xl, m.loaded ? std::optional<Color>(style::accent) : std::nullopt);
    const Rect16 text = layout::after(id, style::ring + style::spool_xl, style::pad);
    const int16_t title_h = style::line_h(style::font_title), body_h = style::line_h(style::font_body);
    const int16_t y = int16_t(text.Top() + (text.Height() - title_h - body_h) / 2);
    ui::label(c, Rect16(text.Left(), y, text.Width(), title_h), ui::raw(m.name.data()), style::font_title, style::text_strong);
    ui::label(c, Rect16(text.Left(), int16_t(y + title_h), text.Width(), body_h), ui::raw(m.status.data()), style::font_body, m.warning ? style::tone_text(style::Tone::warning) : style::text_muted);

    for (uint8_t i = 0; i < SpoolSheetModel::tag_count; ++i) {
        const SpoolSheetModel::Action &a = m.actions[i];
        if (a.shown) {
            ui::button(c, spool_sheet::action(i), { .label = a.label, .icon = a.icon, .look = a.look }, ui::state(m.focus, i, a.enabled));
        }
    }
}

} // namespace od3d
