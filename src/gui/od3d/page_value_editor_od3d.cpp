/// @file
#include "page_value_editor_od3d.hpp"

#include <algorithm>

namespace od3d {

static_assert(value_sheet::track().Top() > value_sheet::keys().Bottom() && value_sheet::track().Bottom() < value_sheet::ok().Top(),
    "un toucher sur les touches ou les boutons ne règle pas la barre");
static_assert(value_sheet::digits().Width() >= text::width("0123456789", style::font_hero), "10 chiffres tiennent en grand");

namespace {
    /// « - » ou « + » en traits de 16 px (la lettre de la police en faisait 6, illisible à bout de bras)
    void key_button(ui::Canvas &c, Rect16 r, bool plus, ui::State st) {
        ui::button(c, r, { .look = ui::Look::raised, .disc = true }, st);
        const Color fg = ui::skin(ui::Look::raised, st, c.ground()).fg;
        c.fill(layout::centered(r, style::icon, style::border_w), fg);
        if (plus) {
            c.fill(layout::centered(r, style::border_w, style::icon), fg);
        }
    }
} // namespace

void draw_value_editor(ui::Canvas &c, const ValueModel &m) {
    using value_sheet::size;
    ui::sheet(c, size, { .tone = style::Tone::neutral, .title = m.label });
    key_button(c, value_sheet::minus(), false, ui::state(m.pressed, value_sheet::key_minus, m.can_lower));
    key_button(c, value_sheet::plus(), true, ui::state(m.pressed, value_sheet::key_plus, m.can_raise));

    // Chiffres en grand, au milieu de « - » et « + » ; l'unité, calée sur leur haut, les suit sans les pousser tant qu'il y a la
    // place. Trop long pour le grand : tout en font_value. Valeur spéciale : son texte seul, au milieu
    const Rect16 zone = value_sheet::digits();
    if (c.touches(zone)) {
        const ui::Text digits = ui::raw(m.digits.data());
        const std::span<const char> number = c.frame().chars(digits);
        const int unit_w = m.unit.empty() ? 0 : ui::width(c.frame().chars(m.unit), style::font_value);
        const int gap = !number.empty() && unit_w ? style::gap : 0;
        const style::FontRole f = ui::width(number, style::font_hero) + gap + unit_w <= zone.Width() ? style::font_hero : style::font_value;
        const int digits_w = ui::width(number, f);
        const int w = std::min<int>(digits_w + gap + unit_w, zone.Width());
        const int x = zone.Left() + std::min((zone.Width() - (digits_w ? digits_w : w)) / 2, zone.Width() - w);
        const int y = zone.Top() + (zone.Height() - style::line_h(f)) / 2;
        if (digits_w) {
            ui::label(c, Rect16(int16_t(x), int16_t(y), uint16_t(std::min(digits_w, w)), style::line_h(f)), digits, f, style::text_strong); // trop long : « ... » dans la zone
        }
        const int unit_y = digits_w ? y + (f == style::font_hero ? style::gap : 0) : zone.Top() + (zone.Height() - style::line_h(style::font_value)) / 2;
        ui::label(c, Rect16(int16_t(x + digits_w + gap), int16_t(unit_y), uint16_t(std::max(0, w - digits_w - gap)), style::line_h(style::font_value)), m.unit, style::font_value,
            style::text_strong);
    }

    ui::bar(c, value_sheet::bar(), uint8_t(std::min<int>(m.permille, 1000) / 10));
    ui::label(c, value_sheet::limits(), ui::raw(m.low.data()), style::font_body, style::text_muted);
    ui::label(c, value_sheet::limits(), ui::raw(m.high.data()), style::font_body, style::text_muted, Align_t::RightCenter());
    ui::button(c, value_sheet::cancel(), { .label = ui::tr(N_("Cancel")), .look = ui::Look::outline }, ui::state(m.pressed, value_sheet::key_cancel));
    ui::button(c, value_sheet::ok(), { .label = ui::tr(N_("Apply")), .look = ui::Look::primary }, ui::state(m.pressed, value_sheet::key_ok));
}

} // namespace od3d
