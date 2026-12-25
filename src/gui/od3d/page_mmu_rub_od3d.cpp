/// @file
#include "page_mmu_rub_od3d.hpp"

namespace od3d {

namespace {

    constexpr int16_t lh = style::line_h(style::font_body);

    /// r, au milieu d'un panneau : une ligne haute de h1, puis gap, puis une de h2
    constexpr Rect16 two(Rect16 panel, int16_t h1, style::FontRole f1, int16_t gap, int16_t h2) {
        const Rect16 in = ui::panel_inner(panel, false);
        return Rect16(in.Left(), style::middle(in, h1 + gap + h2, f1, style::font_body), in.Width(), uint16_t(h1 + gap + h2));
    }

    /// Avant le test : ce qu'il fait (deux lignes dans toutes les langues), puis le gros bouton à venir
    void draw_before(ui::Canvas &c) {
        constexpr Rect16 block = two(mmu_rub_page::body, 2 * lh, style::font_body, style::gap, lh), what = layout::top(block, 2 * lh), when = layout::bottom(block, lh);
        ui::panel(c, mmu_rub_page::body, {});
        ui::paragraph(c, what, ui::tr(N_("The MMU pushes the filament to the extruder, then brings it back. No heating. The spool does not change.")), style::font_body, style::text);
        ui::label(c, when, ui::tr(N_("When you hear rubbing, press \"I hear rubbing\".")), style::font_body, style::text_soft);
    }

    /// Pendant : « Cycle 7 / 25 » et les appuis notés, la phase dessous ; le gros bouton
    void draw_during(ui::Canvas &c, const MmuRubModel &m) {
        constexpr int16_t lv = style::line_h(style::font_value);
        constexpr Rect16 block = two(mmu_rub_page::status, lv, style::font_value, style::gap_s, lh), top = layout::top(block, lv), second = layout::bottom(block, lh);
        ui::panel(c, mmu_rub_page::status, {});
        ui::label(c, top, ui::raw(m.cycle.data()), style::font_value, style::text_strong);
        ui::label(c, top, ui::raw(m.heard.data()), style::font_body, style::text_strong, Align_t::RightCenter());
        ui::label(c, second, m.phase, style::font_body, style::text);
        ui::label(c, second, ui::raw(m.left.data()), style::font_body, style::text_soft, Align_t::RightCenter());
        ui::button(c, mmu_rub_page::rub, { .label = ui::tr(N_("I hear rubbing")), .icon = &img::music_16x16, .look = ui::Look::primary, .font = style::font_title },
            ui::state(m.chrome.focus, MmuRubModel::tag_rub, m.enabled[MmuRubModel::tag_rub]));
    }

    /// Après : les nombres et la bobine en titre ; le verdict (repère de son ton), une ligne par phase (un repère devant une
    /// durée irrégulière), les frottements entendus
    void draw_after(ui::Canvas &c, const MmuRubModel &m) {
        constexpr Rect16 in = ui::panel_inner(mmu_rub_page::body), head = layout::top(in, style::line_h(style::font_title)), rows = layout::below(in, head.Height(), style::gap_s);
        constexpr Rect16 mark = layout::centered(layout::left(head, style::icon), style::icon, style::icon), verdict = layout::after(head, style::icon, style::pad_s);
        ui::panel(c, mmu_rub_page::body, { .title = ui::raw(m.counts.data()), .note = ui::raw(m.slot.data()) });
        ui::tone_icon(c, mark.TopLeft(), m.tone);
        ui::label(c, verdict, m.verdict, style::font_title, style::text_strong);

        Rect16 row = layout::top(rows, lh);
        const auto line = [&](const ui::Text &left, const char *right, Color fg_left, Color fg_right) {
            ui::label(c, row, left, style::font_body, fg_left);
            ui::label(c, row, ui::raw(right), style::font_body, fg_right, Align_t::RightCenter());
            row = Rect16(row.Left(), int16_t(row.Top() + lh + style::ring), row.Width(), row.Height());
        };
        for (const MmuRubModel::PhaseLine &p : m.phases) {
            if (p.irregular) { // devant sa durée
                ui::tone_icon(c, { int16_t(row.Left() + row.Width() - ui::width(c.frame().chars(ui::raw(p.range.data()))) - style::pad_s - style::icon), row.Top() }, style::Tone::warning);
            }
            line(p.name, p.range.data(), style::text, style::text_strong);
        }
        // « Frottements : 4 », et à droite la phase où il y en a eu le plus (après le '\n')
        const char *where = m.rubs.data();
        while (*where && *where++ != '\n') {
        }
        line(ui::raw(m.rubs.data()), where, style::text_soft, style::text_soft);
    }

} // namespace

void draw_mmu_rub(ui::Canvas &c, const MmuRubModel &m) {
    using T = MmuRubModel::Tag;
    c.background(ui::Ground::page);
    switch (m.view) {
    case MmuRubModel::View::before:
        draw_before(c);
        break;
    case MmuRubModel::View::during:
        draw_during(c, m);
        break;
    case MmuRubModel::View::after:
        draw_after(c, m);
        break;
    }
    draw_note(c, m.note.data(), MmuRubModel::note_lines, m.note_tone);

    const ui::ButtonSpec action = m.busy ? ui::ButtonSpec { .label = ui::tr(N_("Cancel")), .icon = &img::cancel_16x16, .look = ui::Look::outline }
                                         : ui::ButtonSpec { .label = ui::tr(N_("Start")), .icon = &img::print_16x16, .look = ui::Look::primary };
    ui::button(c, mmu_rub_page::target(T::tag_action, m.speed), action, ui::state(m.chrome.focus, T::tag_action, m.enabled[T::tag_action]));
    ui::button(c, mmu_rub_page::target(T::tag_cycles, m.speed), { .label = ui::raw(m.cycles.data()), .icon = &img::cycle_16x16 }, ui::state(m.chrome.focus, T::tag_cycles, m.enabled[T::tag_cycles]));
    if (m.speed) {
        ui::button(c, mmu_rub_page::target(T::tag_speed, true), { .label = ui::tr(N_("Pulley speed")), .icon = &img::speed_16x16 }, ui::state(m.chrome.focus, T::tag_speed));
    }
}

} // namespace od3d
