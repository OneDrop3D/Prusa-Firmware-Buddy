/// @file
#include "page_status_od3d.hpp"

#include <algorithm>
#include <cstring>
#include <string_view>

namespace od3d {

namespace {
    bool continuation(char b) {
        return (uint8_t(b) & 0xC0) == 0x80;
    }

    /// Octets des n premiers caractères de s (UTF-8)
    size_t bytes_of(std::span<const char> s, size_t n) {
        size_t i = 0;
        for (size_t glyph = 0; i < s.size(); ++i) {
            if (!continuation(s[i]) && glyph++ == n) {
                break;
            }
        }
        return i;
    }
} // namespace

uint8_t paragraph(ui::Canvas &c, Rect16 r, const ui::Text &t, style::FontRole font, Color fg, uint8_t lines, Align_t align) {
    if (!c.touches(r)) {
        return 0;
    }
    // style-debut: en attente du socle (un paragraphe coupé aux espaces : ui::label ne fait qu'une ligne)
    const std::span<const char> s = c.frame().chars(t);
    const size_t max = std::max<int>(r.Width() / style::char_w(font), 4);
    const int lh = style::line_h(font);
    size_t at = 0;
    uint8_t n = 0;
    for (; n < lines && (n + 1) * lh <= r.Height(); ++n) {
        while (at < s.size() && s[at] == ' ') {
            ++at;
        }
        if (at >= s.size()) {
            break;
        }
        std::span<const char> rest = s.subspan(at);
        size_t end = bytes_of(rest, max); // ce qui tient
        size_t next = end;
        if (const char *nl = static_cast<const char *>(memchr(rest.data(), '\n', end)); nl) {
            end = next = size_t(nl - rest.data());
            ++next;
        } else if (end < rest.size() && rest[end] != ' ') {
            // Coupé au dernier espace qui tient ; un mot plus long que la ligne est coupé net
            const size_t space = std::string_view(rest.data(), end).rfind(' ');
            if (space != std::string_view::npos && space > 0) {
                end = next = space;
            }
        }
        const Rect16 line(r.Left(), int16_t(r.Top() + n * lh), r.Width(), uint16_t(lh));
        const bool last = n + 1 == lines || (n + 2) * lh > r.Height();
        if (last && at + next < s.size()) {
            // Il reste du texte : « ... » à la fin de la dernière ligne
            std::array<char, 64> cut {};
            const size_t keep = std::min(bytes_of(rest, max - 3), cut.size() - 4);
            memcpy(cut.data(), rest.data(), keep);
            memcpy(cut.data() + keep, "...", 3);
            c.text(line, std::span<const char>(cut.data(), keep + 3), font, fg, align);
            return n + 1;
        }
        c.text(line, rest.first(end), font, fg, align);
        at += next;
    }
    // style-fin
    return n;
}

void draw_status_sheet(ui::Canvas &c, const StatusSheetModel &m) {
    constexpr ui::SheetSize s = ui::SheetSize::small;
    ui::sheet(c, s, { .tone = m.tone, .title = ui::raw(m.title.data()) });
    paragraph(c, ui::sheet_text(s), ui::raw(m.text.data()), style::font_body, style::text, 3);
    for (uint8_t i = 0; i < m.count && i < m.buttons.size(); ++i) {
        ui::button(c, status_sheet_button(i, m.count), { .label = m.buttons[i], .look = m.looks[i] }, ui::state(m.focus, i, m.enabled[i]));
    }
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
    const uint8_t title_lines = paragraph(c, title, m.title, style::font_title, style::text_strong, 2);

    // Dessous : le texte de Prusa, puis « Pendant : … » et le lien, calés en bas du panneau
    const int lh = style::line_h(style::font_body);
    const Rect16 foot = layout::bottom(inner, int16_t(2 * lh));
    const Rect16 text = Rect16::fromLTRB(inner.Left(), int16_t(head.Top() + std::max<int>(title_lines, 1) * style::line_h(style::font_title) + style::gap_s), inner.Left() + inner.Width(), foot.Top() - style::gap_s);
    paragraph(c, text, ui::raw(m.text.data()), style::font_body, style::text, uint8_t(text.Height() / lh));
    ui::label(c, layout::top(foot, int16_t(lh)), ui::raw(m.during.data()), style::font_body, style::text_soft);
    ui::label(c, layout::bottom(foot, int16_t(lh)), ui::raw(m.link.data()), style::font_body, style::text_muted);

    for (uint8_t i = 0; i < m.count && i < m.buttons.size(); ++i) {
        ui::button(c, load_error_button(i, m.count), { .label = m.buttons[i], .look = m.looks[i] }, ui::state(m.focus, i));
    }
}

} // namespace od3d
