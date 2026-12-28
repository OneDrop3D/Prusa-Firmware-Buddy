/// @file
#include "page_wiper_guide_od3d.hpp"

namespace od3d {

namespace {

    using M = WiperGuideModel;
    using wiper_guide::Step;
    constexpr int16_t lh = style::line_h(style::font_body);

    /// La brosse vue de dessus, ses quatre coins dans l'ordre du tour : faits, celui à atteindre, à venir
    void top_view(ui::Canvas &c, Rect16 r, Step step) {
        const Rect16 pad = layout::inset(r, style::pad_s);
        c.round(pad, style::radius_small, style::tile);
        for (int16_t x = int16_t(pad.Left() + style::pad); x < pad.Left() + pad.Width() - style::pad_s; x += style::pad_s) { // les poils
            c.fill(Rect16(x, int16_t(pad.Top() + style::gap), style::line_w, pad.Height() - 2 * style::gap), style::grid);
        }
        const uint8_t now = wiper_guide::corner_of(step);
        for (uint8_t i = 0; i < 4; ++i) {
            const bool right = i == 1 || i == 2, behind = i >= 2; // l'avant de l'imprimante en bas
            const int16_t x = int16_t(pad.Left() + (right ? int(pad.Width()) : 0)), y = int16_t(pad.Top() + (behind ? 0 : int(pad.Height())));
            const bool here = i == now;
            const Rect16 dot = layout::centered(Rect16(x, y, 1, 1), here ? style::icon : style::dot, here ? style::icon : style::dot);
            c.round(dot, style::pill(dot.Height()), here ? style::accent : i < now ? style::tone_text(style::Tone::ok) : style::text_muted);
        }
    }

    /// La pointe et le dessus de la brosse, de côté : posée dessus, ou enfoncée
    void side_view(ui::Canvas &c, Rect16 r, bool pressed) {
        const Rect16 pad = layout::bottom(layout::inset(r, style::pad_s), r.Height() / 2 - style::pad_s);
        for (int16_t x = pad.Left(); x < pad.Left() + pad.Width(); x += style::gap_s) {
            c.fill(Rect16(x, pad.Top(), style::border_w, pad.Height()), style::grid);
        }
        c.fill(layout::top(pad, style::line_w), style::accent);
        const int16_t tip = int16_t(pad.Top() + (pressed ? style::pad : 0)), cx = int16_t(r.Left() + r.Width() / 2);
        for (int16_t i = 0; i < style::pad; ++i) { // le cône de la buse
            c.fill(Rect16(int16_t(cx - 2 - i), int16_t(tip - 1 - i), uint16_t(2 * i + style::gap_s), 1), style::text_strong);
        }
        c.fill(Rect16(int16_t(cx - style::pad - 2), int16_t(tip - 2 * style::pad), uint16_t(2 * style::pad + style::gap_s), style::pad), style::text_strong);
    }

    void keys(ui::Canvas &c, const M &m) {
        using move::Arrow;
        struct Key {
            Arrow arrow;
            const char *label;
            bool above;
        };
        static constexpr Key cross[] = {
            { Arrow::left, "X-", false }, { Arrow::right, "X+", false }, { Arrow::up, "Y+", false }, { Arrow::down, "Y-", true }, {},
            { Arrow::up_left, nullptr, false }, { Arrow::up_right, nullptr, false }, { Arrow::down_left, nullptr, false }, { Arrow::down_right, nullptr, false }
        };
        static constexpr const char *steps[] = { "0.1", "1", "10" };
        ui::body(c, move::cross, ui::Look::card);
        for (uint8_t tag = 0; tag < std::size(cross); ++tag) {
            const ui::State st { .focused = m.chrome.focus == tag, .disabled = tag != M::tag_step && !m.jog };
            if (tag == M::tag_step) {
                const Rect16 key = move::key(tag), two = layout::centered(key, key.Width(), style::line_h(style::font_title) + lh);
                ui::button(c, key, {}, st);
                ui::label(c, layout::top(two, style::line_h(style::font_title)), ui::raw(steps[m.jog_step]), style::font_title, style::text_strong, Align_t::Center());
                ui::label(c, layout::bottom(two, lh), ui::raw("mm"), style::font_body, style::text_soft, Align_t::Center());
            } else {
                move::arrow_key(c, move::key(tag), cross[tag].arrow, cross[tag].label ? ui::raw(cross[tag].label) : ui::Text {}, cross[tag].above, st);
            }
        }
        ui::label(c, move::value_line(0), ui::raw(m.z_text.data()), style::font_body, style::text_muted, Align_t::Center());
        for (const uint8_t tag : { MoveModel::tag_z_plus, MoveModel::tag_z_minus }) {
            move::bed_key(c, move::key(tag), tag == MoveModel::tag_z_plus, { .focused = m.chrome.focus == tag, .disabled = !m.jog });
        }
    }

} // namespace

void draw_wiper_guide(ui::Canvas &c, const M &m) {
    c.background(ui::Ground::page);
    if (m.jog) {
        keys(c, m);
    }
    const Rect16 panel = wiper_guide_page::text_panel(m.jog);
    ui::panel(c, panel, {});
    const Rect16 in = ui::panel_inner(panel, false);
    const Rect16 head = layout::top(in, style::line_h(style::font_title));
    if (m.busy) {
        ui::spinner(c, layout::left(head, style::icon), m.spin);
    } else if (m.warning) {
        ui::tone_icon(c, { head.Left(), int16_t(head.Top() + (head.Height() - style::icon) / 2) }, style::Tone::warning);
    }
    ui::label(c, m.busy || m.warning ? layout::after(head, style::icon, style::pad_s) : head, ui::raw(m.title.data()), style::font_title, style::text_strong);
    const Rect16 below = layout::below(in, head.Height(), style::gap_s);
    constexpr uint8_t lines = 3;
    const bool half = !m.jog && !m.busy && wiper_guide::is_corner(m.step);
    ui::paragraph(c, m.jog ? layout::top(below, lines * lh) : half ? layout::column(below, 2, 0) : below, m.text, style::font_body, style::text, m.jog ? lines : UINT8_MAX);
    if (m.jog) {
        const Rect16 view = layout::below(layout::above(below, lh, style::gap_s), lines * lh, style::gap_s);
        wiper_guide::is_corner(m.step) ? top_view(c, layout::centered(view, view.Width() - 2 * style::pad, view.Height()), m.step) : side_view(c, view, m.step == Step::depth);
        ui::label(c, layout::bottom(in, lh), ui::raw(m.value.data()), style::font_body, style::text_soft, Align_t::Center());
    }
    if (half) { // tête poussée à la main : le coin à atteindre
        top_view(c, layout::centered(layout::column(below, 2, 1), move::cross.Width(), below.Height() / 2), m.step);
    }
    if (!m.next.empty()) {
        ui::button(c, wiper_guide_page::button(0), m.next, ui::Look::primary, ui::state(m.chrome.focus, M::tag_next, !m.busy));
    }
    if (m.hand) {
        ui::button(c, wiper_guide_page::button(1), m.second, ui::Look::raised, ui::state(m.chrome.focus, M::tag_hand, !m.busy));
    }
    if (m.back) {
        ui::button(c, wiper_guide_page::button(2), ui::tr(N_("Back")), ui::Look::outline, ui::state(m.chrome.focus, M::tag_back, !m.busy));
    }
}

} // namespace od3d
