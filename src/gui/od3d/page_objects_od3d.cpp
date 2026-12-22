/// @file
#include "page_objects_od3d.hpp"

namespace od3d {

namespace {

    /// Une ligne de la légende : le carré de la couleur, puis le texte
    void key(ui::Canvas &c, Rect16 line, ObjectState s, const ui::Text &text, Color fg) {
        const Rect16 square = layout::centered(layout::left(line, style::pad), style::pad, style::pad);
        c.fill(square, object_fill(s));
        if (s == ObjectState::canceled) { // comme sur le plan : contour et croix
            c.border(square, 0, style::danger, style::line_w);
            c.line({ square.Left(), square.Top() }, { int16_t(square.Right()), int16_t(square.Bottom()) }, style::line_w, style::danger);
            c.line({ int16_t(square.Right()), square.Top() }, { square.Left(), int16_t(square.Bottom()) }, style::line_w, style::danger);
        }
        ui::label(c, layout::after(line, style::pad, style::gap), text, style::font_body, fg);
    }

    ui::Text state_text(ObjectState s) {
        switch (s) {
        case ObjectState::printing:
            return ui::tr(N_("Printing now"));
        case ObjectState::canceled:
            return ui::tr(N_("Canceled"));
        default:
            return ui::tr(N_("Still to print"));
        }
    }

} // namespace

void draw_objects(ui::Canvas &c, const ObjectsModel &m) {
    using M = ObjectsModel;
    c.background(ui::Ground::page);
    const Rect16 map = objects::map(m.bed_x, m.bed_y);
    ui::body(c, map, ui::skin(ui::Look::well, {}, c.ground())); // sous le plan : il est peint après le flux

    // L'objet choisi : son nom (gras s'il tient), son état, sa place ; puis la consigne
    const Rect16 info = objects::info(map);
    const int16_t lh = style::line_h(style::font_body);
    const auto line = [&](int16_t y) { return Rect16(info.Left(), y, info.Width(), lh); };
    int16_t y = info.Top();
    if (m.chosen) {
        const style::FontRole font = ui::fit(c, m.label, info.Width());
        ui::label(c, layout::top(info, style::line_h(font)), m.label, font, style::text_strong);
        y += style::line_h(font) + style::gap_s;
        ui::label(c, line(y), state_text(m.state), style::font_body, style::text); // un mot : son carré est dans la légende
        y += lh;
        if (!m.placed && m.state != ObjectState::canceled) {
            ui::label(c, line(y), ui::tr(N_("Place not known yet")), style::font_body, style::text_muted);
        }
        y += lh;
    }
    ui::label(c, line(y), ui::tr(N_("Tap an object")), style::font_body, style::text_muted);

    // La légende du plan, en bas de la colonne, sous un trait
    const Rect16 legend = layout::bottom(info, 3 * lh);
    c.fill(Rect16(legend.Left(), int16_t(legend.Top() - style::gap_s), legend.Width(), style::line_w), style::line);
    key(c, layout::row(legend, 3, 0, 0), ObjectState::printing, ui::tr(N_("Printing now")), style::text_muted);
    key(c, layout::row(legend, 3, 1, 0), ObjectState::canceled, ui::tr(N_("Canceled")), style::text_muted);
    key(c, layout::row(legend, 3, 2, 0), ObjectState::waiting, ui::tr(N_("Still to print")), style::text_muted);

    ui::button(c, objects::step(map, 0), { .icon = &img::arrow_left_10x16 }, ui::state(m.chrome.focus, M::tag_previous, m.can_step));
    ui::button(c, objects::step(map, 1), { .icon = &img::arrow_right_10x16 }, ui::state(m.chrome.focus, M::tag_next, m.can_step));
    ui::button(c, objects::cancel(map), { .label = ui::tr(N_("Cancel this object")), .look = ui::Look::danger }, ui::state(m.chrome.focus, M::tag_cancel, m.can_cancel));
}

} // namespace od3d
