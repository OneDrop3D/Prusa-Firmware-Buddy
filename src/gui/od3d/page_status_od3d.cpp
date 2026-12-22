/// @file
#include "page_status_od3d.hpp"

#include <algorithm>
#include <span>
#include <string_view>

namespace od3d {

void StatusSheetModel::fit() {
    const Rect16 r = ui::sheet_text(ui::SheetSize::small);
    size = ui::sheet_fit(style::line_h(style::font_title) + style::gap + ui::line_count(text.data(), r.Width()) * style::line_h(style::font_body));
}

void draw_status_sheet(ui::Canvas &c, const StatusSheetModel &m) {
    const ui::SheetSize s = m.size;
    ui::sheet(c, s, { .tone = m.tone, .title = ui::raw(m.title.data()), .busy = m.busy, .spin = m.spin, .percent = m.percent });
    ui::paragraph(c, ui::sheet_text(s), ui::raw(m.text.data()), style::font_body, style::text, m.busy ? 2 : UINT8_MAX, Align_t::LeftCenter(),
        m.tone == style::Tone::danger ? style::text_soft : style::text); // une question garde sa dernière phrase en clair
    if (m.busy && m.percent >= 0) {
        ui::bar(c, status_sheet_bar(), uint8_t(m.percent));
        ui::percent(c, ui::sheet_title(s), m.percent);
    }
    for (uint8_t i = 0; i < m.count && i < m.buttons.size(); ++i) {
        ui::button(c, status_sheet_button(i, m.count), { .label = m.buttons[i], .look = m.looks[i] }, ui::state(m.focus, i, m.enabled[i]));
    }
}

void ConfirmModel::fit() {
    const std::string_view all(text.data());
    const std::string_view head = all.substr(0, all.find('\n'));
    const uint16_t width = confirm_text().Width();
    int h = 0;
    if (ui::glyphs(std::span(head.data(), head.size())) * style::char_w(style::font_title) <= width) {
        body = uint8_t(std::min(head.size() + 1, all.size()));
        text[head.size()] = '\0';
        h = style::line_h(style::font_title) + (body < all.size() ? style::gap_s : 0);
    }
    size = ui::sheet_fit(h + ui::line_count(all.substr(body), width) * style::line_h(style::font_body));
}

void draw_confirm(ui::Canvas &c, const ConfirmModel &m) {
    const ui::SheetSize s = m.size;
    ui::sheet(c, s, {});
    ui::tone_icon(c, point_i16_t { ui::sheet_mark(s).Left(), ui::sheet_mark(s).Top() }, m.tone);
    const Rect16 r = confirm_text(s);
    if (m.body) {
        ui::label(c, layout::top(r, style::line_h(style::font_title)), ui::raw(m.text.data()), style::font_title, style::text_strong);
    }
    ui::paragraph(c, m.body ? layout::below(r, style::line_h(style::font_title), style::gap_s) : r, ui::raw(m.text.data() + m.body), style::font_body,
        m.body ? style::text : style::text_strong, ConfirmModel::lines);
    const ui::Look yes = m.tone == style::Tone::danger ? ui::Look::danger : m.tone == style::Tone::warning ? ui::Look::raised
                                                                                                           : ui::Look::primary;
    ui::button(c, status_sheet_button(0, 2), { .label = m.yes, .look = yes }, ui::state(m.focus, 0));
    ui::button(c, status_sheet_button(1, 2), { .label = m.no, .look = ui::Look::outline }, ui::state(m.focus, 1));
}

void draw_load_error(ui::Canvas &c, const LoadErrorModel &m) {
    c.background(ui::Ground::page);
    // Le panneau, de sous l'en-tête jusqu'au pied (l'écran n'a pas d'onglets : une erreur garde tout l'écran)
    const Rect16 box = Rect16::fromLTRB(style::page.Left(), style::top, style::page.Left() + style::page.Width(), layout::footer.Top() - style::gap);
    ui::body(c, box, ui::skin(ui::Look::card, {}, c.ground()));
    const Rect16 inner = layout::inset(box, style::pad);
    const Rect16 head = layout::top(inner, 2 * style::line_h(style::font_title));
    ui::tone_icon(c, point_i16_t { head.Left(), int16_t(head.Top() + (style::line_h(style::font_title) - style::icon) / 2) }, m.tone);
    const Rect16 title = layout::after(head, style::icon);
    const uint8_t title_lines = ui::paragraph(c, title, m.title, style::font_title, style::text_strong, 2);

    // Dessous : le texte de Prusa, puis « Pendant : … » et le lien, calés en bas du panneau
    const int lh = style::line_h(style::font_body);
    const Rect16 foot = layout::bottom(inner, int16_t(2 * lh));
    const Rect16 text = Rect16::fromLTRB(inner.Left(), int16_t(head.Top() + std::max<int>(title_lines, 1) * style::line_h(style::font_title) + style::gap_s), inner.Left() + inner.Width(), foot.Top() - style::gap_s);
    ui::paragraph(c, text, ui::raw(m.text.data()), style::font_body, style::text, uint8_t(text.Height() / lh));
    ui::label(c, layout::top(foot, int16_t(lh)), ui::raw(m.during.data()), style::font_body, style::text_soft);
    ui::label(c, layout::bottom(foot, int16_t(lh)), ui::raw(m.link.data()), style::font_body, style::text_muted);

    for (uint8_t i = 0; i < m.count && i < m.buttons.size(); ++i) {
        ui::button(c, load_error_button(i, m.count), { .label = m.buttons[i], .look = m.looks[i] }, ui::state(m.focus, i));
    }
}

} // namespace od3d
