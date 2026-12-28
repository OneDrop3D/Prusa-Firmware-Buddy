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
        ui::button(c, status_sheet_button(i, m.count), m.buttons[i], m.looks[i], ui::state(m.focus, i, m.enabled[i]));
    }
}

bool ConfirmModel::fit() {
    const std::string_view all(text.data());
    const std::string_view head = all.substr(0, all.find('\n'));
    const uint16_t room = confirm_text().Width();
    int h = 0;
    if (text::width(head, style::font_title) <= room) {
        body = uint8_t(std::min(head.size() + 1, all.size()));
        text[head.size()] = '\0';
        h = style::line_h(style::font_title) + (body < all.size() ? style::gap_s : 0);
    }
    width = uint16_t(text::balanced(all.substr(body), room));
    h += ui::line_count(all.substr(body), width) * style::line_h(style::font_body);
    size = ui::sheet_fit(h);
    return h <= confirm_text(size).Height();
}

void draw_confirm(ui::Canvas &c, const ConfirmModel &m) {
    const ui::SheetSize s = m.size;
    ui::sheet(c, s, { .handle = !m.must_answer() });
    ui::tone_icon(c, point_i16_t { ui::sheet_mark(s).Left(), ui::sheet_mark(s).Top() }, m.tone);
    const Rect16 r = confirm_text(s);
    if (m.body) {
        ui::label(c, layout::top(r, style::line_h(style::font_title)), ui::raw(m.text.data()), style::font_title, style::text_strong);
    }
    ui::paragraph(c, layout::left(m.body ? layout::below(r, style::line_h(style::font_title), style::gap_s) : r, int16_t(m.width)), ui::raw(m.text.data() + m.body), style::font_body,
        m.body ? style::text : style::text_strong);
    const ui::Look first = m.count == 1 || m.tone == style::Tone::neutral ? ui::Look::primary : m.tone == style::Tone::danger && !m.message ? ui::Look::danger
                                                                                                                                             : ui::Look::raised;
    for (uint8_t i = 0; i < m.count; ++i) {
        ui::button(c, status_sheet_button(i, m.count), m.buttons[i], i == m.primary ? first : ui::Look::outline, ui::state(m.focus, i));
    }
}

void draw_load_error(ui::Canvas &c, const LoadErrorModel &m) {
    c.background(ui::Ground::page);
    // Le panneau, de sous l'en-tête jusqu'aux boutons (l'écran n'a pas d'onglets : une erreur garde tout l'écran)
    constexpr Rect16 box = layout::above(load_error_page, style::h_button);
    ui::body(c, box, ui::Look::card);
    const Rect16 in = layout::inset(box, style::pad);
    ui::tone_icon(c, point_i16_t { in.Left(), int16_t(in.Top() + (style::line_h(style::font_title) - style::icon) / 2) }, m.tone);
    // Tout est aligné sur le titre, comme dans une feuille : le texte de Prusa, puis « Pendant : … » et le lien, en bas du panneau
    const Rect16 inner = layout::after(in, style::icon);
    const uint8_t title_lines = ui::paragraph(c, inner, m.title, style::font_title, style::text_strong, 2);

    const int lh = style::line_h(style::font_body);
    const bool selector = m.selector[0];
    const Rect16 foot = layout::bottom(inner, int16_t(selector ? lh + style::h_button : 2 * lh));
    const Rect16 hint = layout::above(inner, foot.Height(), style::gap_s);
    if (selector) {
        ui::label(c, layout::bottom(hint, int16_t(lh)), ui::tr(N_("First take the filament out of the selector")), style::tone_color(style::Tone::warning));
    }
    const Rect16 text = Rect16::fromLTRB(inner.Left(), int16_t(inner.Top() + std::max<int>(title_lines, 1) * style::line_h(style::font_title) + style::pad_s), inner.Left() + inner.Width(), foot.Top() - style::pad_s - (selector ? lh : 0));
    ui::paragraph(c, text, ui::raw(m.text.data()), style::font_body, style::text, uint8_t(text.Height() / lh));
    ui::label(c, layout::top(foot, int16_t(lh)), ui::raw(m.during.data()), style::text_soft);
    ui::label(c, layout::bottom(foot, int16_t(lh)), ui::raw(m.link.data()), style::text_muted);
    if (selector) {
        for (const bool right : { false, true }) {
            ui::button(c, load_error_arrow(right), { .icon = right ? &img::arrow_right_10x16 : &img::arrow_left_10x16 }, ui::state(m.focus, uint8_t(LoadErrorModel::arrow + right), !m.answered));
        }
        const Rect16 between = layout::before(layout::after(load_error_selector, style::h_key, style::gap_s), style::h_key, style::gap_s);
        ui::label(c, layout::centered(between, between.Width(), int16_t(lh)), ui::raw(m.selector.data()), style::font_body, style::text, Align_t::Center());
    }

    for (uint8_t i = 0; i < m.count && i < m.buttons.size(); ++i) {
        ui::button(c, load_error_button(i, m.count), m.buttons[i], m.looks[i], ui::state(m.focus, i, !m.answered));
    }
}

} // namespace od3d
