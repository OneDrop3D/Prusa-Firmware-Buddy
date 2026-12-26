/// @file
/// OneDrop3D (26/12) : les textes que Prusa peint lui-même (alertes, clavier, assistants, boutons) dans notre police, à leur
/// place et dans leurs couleurs. Ils passent tous par render_text_align : il suffit de prendre sa place (render_text_hook)
#include "prusa_text_od3d.hpp"

#include "page_screen_od3d.hpp"
#include "text_od3d.hpp"
#include "ui_od3d.hpp"

#include <display_helper.h>
#include <fonts.hpp>

#include <algorithm>
#include <array>
#include <cstring>

namespace od3d {

namespace {
    struct Job {
        std::array<char, 512> text {}; ///< les plus longs textes de Prusa : 430 octets
        Rect16 all, lines {}; ///< à remplir ; à écrire
        style::FontRole font;
        Color bg, fg;
        Align_t::horizontal side;
        uint8_t count = 1;
    };

    uint8_t count_lines(std::string_view s, int width, style::FontRole font) {
        uint8_t n = 0;
        for (size_t at = 0; at < s.size(); ++n) {
            at = text::next_line(s, at, width, font).next;
        }
        return n;
    }

    void paint_job(ui::Canvas &c, const void *job) {
        const Job &j = *static_cast<const Job *>(job);
        c.fill(j.all, j.bg);
        if (j.count == 1) {
            ui::label(c, j.lines, ui::raw(j.text.data()), j.font, j.fg, Align_t(j.side, Align_t::vertical::center));
        } else {
            ui::paragraph(c, j.lines, ui::raw(j.text.data()), j.font, j.fg, j.count, Align_t(j.side, Align_t::vertical::center));
        }
    }

    /// Faux : un texte qui ne tiendrait pas dans notre police, que Prusa écrit dans la sienne
    bool paint(Rect16 rc, const string_view_utf8 &view, Font font, Color bg, Color fg, padding_ui8_t padding, text_flags flags, bool fill_rect) {
        const font_t &old = *resource_font(font);
        if (old.h > style::line_h(style::font_value)) {
            return false; // de grands chiffres : notre plus grande police n'a pas les lettres
        }
        Job j { .all = rc, .font = style::font_body, .bg = bg, .fg = fg, .side = flags.align.Horizontal() };
        if (view.copyToRAM(j.text.data(), j.text.size()) + 1 >= j.text.size()) {
            return false;
        }
        Rect16 in = rc;
        in.CutPadding(padding);
        const std::string_view s(j.text.data());
        bool several = bool(flags.multiline);
        // La plus haute des autres : un titre, même là où il pourrait prendre plusieurs lignes ; pas un long texte
        if (old.h > style::line_h(style::font_title) && (!several || (s.find('\n') == s.npos && text::width(s, style::font_title) <= in.Width()))) {
            j.font = style::font_title;
            several = false;
        }
        const int lh = style::line_h(j.font);
        j.count = several ? count_lines(s, in.Width(), j.font) : 1;
        int width = in.Width();
        if (j.count <= 1) {
            j.count = 1;
            if (width = text::width(s, j.font); width > in.Width()) {
                j.font = style::font_body;
                width = text::width(s, j.font);
            }
            if (width > in.Width() && int(view.computeNumUtf8Chars()) * old.w <= in.Width()) {
                return false; // des capitales, plus larges chez nous
            }
        } else if (j.count * lh > in.Height()) {
            return false;
        }
        const int h = j.count * lh, room = in.Height() - h;
        const Align_t::vertical v = flags.align.Vertical();
        const int y = in.Top() + (v == Align_t::vertical::center || room < 0 ? room / 2 : v == Align_t::vertical::bottom ? room : 0);
        j.lines = Rect16(in.Left(), int16_t(y), in.Width(), uint16_t(h));
        if (!fill_rect) { // le texte seul, sur son fond
            const int w = std::min<int>(width, in.Width());
            const int x = j.side == Align_t::horizontal::center && w < in.Width() ? ui::blank(s.substr(0, s.find('\n')), j.font).left_in(in, w)
                : j.side == Align_t::horizontal::right                            ? in.Left() + in.Width() - w
                                                                                  : int(in.Left());
            j.all = Rect16(int16_t(x), j.lines.Top(), uint16_t(w), j.lines.Height()).Intersection(in);
        }
        if (!s.empty() || fill_rect) {
            ui::render(j.all, paint_job, &j, ui::screen_sink);
        }
        return true;
    }
} // namespace

void take_prusa_texts() {
    render_text_hook = paint;
}

uint16_t prusa_text_width(const string_view_utf8 &text) {
    std::array<char, 48> s;
    text.copyToRAM(s.data(), s.size());
    return uint16_t(text::width(s.data(), style::font_body));
}

} // namespace od3d
