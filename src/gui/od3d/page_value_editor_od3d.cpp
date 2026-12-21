/// @file
#include "page_value_editor_od3d.hpp"

#include <algorithm>

namespace od3d {

static_assert(value_sheet::track().Top() > value_sheet::keys().Bottom() && value_sheet::track().Bottom() < value_sheet::ok().Top(),
    "un toucher sur les touches ou les boutons ne règle pas la barre");
static_assert(value_sheet::digits().Width() >= 10 * style::char_w(style::font_hero), "10 chiffres tiennent en grand");

void draw_value_editor(ui::Canvas &c, const ValueModel &m) {
    using value_sheet::size;
    ui::sheet(c, size, { .tone = style::Tone::neutral, .title = m.label });
    ui::button(c, value_sheet::minus(), { .label = ui::raw("-"), .look = ui::Look::raised, .disc = true, .font = style::font_value }, ui::state(m.pressed, value_sheet::key_minus, m.can_lower));
    ui::button(c, value_sheet::plus(), { .label = ui::raw("+"), .look = ui::Look::raised, .disc = true, .font = style::font_value }, ui::state(m.pressed, value_sheet::key_plus, m.can_raise));

    // Chiffres en grand, l'unité calée sur leur haut ; trop long pour le grand : tout en font_value. Valeur spéciale :
    // son texte seul, au milieu
    const Rect16 zone = value_sheet::digits();
    if (c.touches(zone)) {
        const ui::Text digits = ui::raw(m.digits.data());
        const int n_digits = int(ui::glyphs(c.frame().chars(digits)));
        const int n_unit = int(ui::glyphs(c.frame().chars(m.unit)));
        const int unit_w = n_unit * style::char_w(style::font_value);
        const int gap = n_digits && n_unit ? style::gap : 0;
        const style::FontRole f = n_digits * style::char_w(style::font_hero) + gap + unit_w <= zone.Width() ? style::font_hero : style::font_value;
        const int digits_w = n_digits * style::char_w(f);
        const int w = std::min<int>(digits_w + gap + unit_w, zone.Width());
        const int x = zone.Left() + (zone.Width() - w) / 2;
        const int y = zone.Top() + (zone.Height() - style::line_h(f)) / 2;
        if (n_digits) {
            ui::label(c, Rect16(int16_t(x), int16_t(y), uint16_t(std::min(digits_w, w)), style::line_h(f)), digits, f, style::text_strong); // trop long : « ... » dans la zone
        }
        const int unit_y = n_digits ? y + (f == style::font_hero ? style::gap : 0) : zone.Top() + (zone.Height() - style::line_h(style::font_value)) / 2;
        ui::label(c, Rect16(int16_t(x + digits_w + gap), int16_t(unit_y), uint16_t(std::max(0, w - digits_w - gap)), style::line_h(style::font_value)), m.unit, style::font_value,
            style::text_strong);
    }

    ui::bar(c, value_sheet::bar(), uint8_t(std::min<int>(m.permille, 1000) / 10));
    ui::button(c, value_sheet::cancel(), { .label = ui::tr(N_("Cancel")), .look = ui::Look::outline }, ui::state(m.pressed, value_sheet::key_cancel));
    ui::button(c, value_sheet::ok(), { .label = ui::tr(N_("OK")), .look = ui::Look::primary }, ui::state(m.pressed, value_sheet::key_ok));
}

} // namespace od3d
