/// @file
#include "page_objects_od3d.hpp"

namespace od3d {

namespace {

    /// Un état, dans sa couleur sur le plan : le carré, puis le mot ; en clair (on) : c'est celui de l'objet choisi
    void key(ui::Canvas &c, Rect16 line, ObjectState s, bool on) {
        const Rect16 square = layout::centered(layout::left(line, style::pad), style::pad, style::pad);
        c.fill(square, object_fill(s));
        if (s == ObjectState::canceled) { // comme sur le plan : contour et croix
            c.border(square, 0, style::danger, style::line_w);
            c.line({ square.Left(), square.Top() }, { int16_t(square.Right()), int16_t(square.Bottom()) }, style::line_w, style::danger);
            c.line({ int16_t(square.Right()), square.Top() }, { square.Left(), int16_t(square.Bottom()) }, style::line_w, style::danger);
        }
        const char *const words = s == ObjectState::printing ? N_("Printing now") : s == ObjectState::canceled ? static_cast<const char *>(N_("Canceled")) : N_("Still to print");
        ui::label(c, layout::after(line, style::pad), ui::tr(words), style::font_body, on ? style::text_strong : style::text_muted);
    }

} // namespace

void draw_objects(ui::Canvas &c, const ObjectsModel &m) {
    using M = ObjectsModel;
    c.background(ui::Ground::page);
    const Rect16 map = objects::map(m.bed_x, m.bed_y);
    ui::body(c, map, ui::skin(ui::Look::well, {}, c.ground())); // sous le plan, qui se peint dans son trou du flux

    // L'objet choisi : son nom (gras s'il tient) ; sous un trait, les couleurs du plan, la sienne en clair ; en bas, comment en
    // choisir un autre
    const Rect16 info = objects::info(map);
    constexpr int16_t lh = style::line_h(style::font_body), name_h = style::line_h(style::font_title), pitch = lh + style::ring;
    if (m.chosen) {
        ui::label(c, layout::top(info, name_h), m.label, ui::fit(c, m.label, info.Width()), style::text_strong);
    }
    c.fill(Rect16(info.Left(), int16_t(info.Top() + name_h + style::gap_s), info.Width(), style::line_w), style::line);
    int16_t y = int16_t(info.Top() + name_h + style::gap);
    for (const ObjectState s : { ObjectState::printing, ObjectState::waiting, ObjectState::canceled }) {
        key(c, Rect16(info.Left(), y, info.Width(), lh), s, m.chosen && m.state == s);
        y += pitch;
    }
    const Rect16 hint = layout::bottom(info, lh);
    ui::label(c, hint, ui::tr(N_("Tap an object")), style::font_body, style::text_soft);
    if (m.chosen && !m.placed && m.state != ObjectState::canceled) {
        ui::label(c, layout::bottom(layout::above(info, lh, style::ring), lh), ui::tr(N_("Place not known yet")), style::font_body, style::text_soft);
    }

    ui::button(c, objects::step(map, 0), { .icon = &img::arrow_left_10x16 }, ui::state(m.chrome.focus, M::tag_previous, m.can_step));
    ui::button(c, objects::step(map, 1), { .icon = &img::arrow_right_10x16 }, ui::state(m.chrome.focus, M::tag_next, m.can_step));
    ui::button(c, objects::cancel(map), { .label = ui::tr(N_("Cancel this object")), .look = ui::Look::danger }, ui::state(m.chrome.focus, M::tag_cancel, m.can_cancel));
}

} // namespace od3d
