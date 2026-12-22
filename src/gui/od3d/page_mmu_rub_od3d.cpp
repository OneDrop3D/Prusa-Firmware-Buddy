/// @file
#include "page_mmu_rub_od3d.hpp"

namespace od3d {

namespace {

    /// Avant le test : ce qu'il fait, puis le gros bouton à venir
    void draw_before(ui::Canvas &c) {
        const Rect16 in = ui::panel(c, mmu_rub_page::body, {});
        const uint8_t n = ui::paragraph(c, in, ui::tr(N_("The MMU pushes the filament to the extruder, then brings it back. No heating. The spool does not change.")), style::font_body, style::text);
        ui::paragraph(c, layout::below(in, int16_t(n * style::line_h(style::font_body))), ui::tr(N_("When you hear rubbing, press \"I hear rubbing\".")), style::font_body, style::text_soft);
    }

    /// Pendant : « Cycle 7 / 25 » et les appuis notés, la phase dessous ; le gros bouton
    void draw_during(ui::Canvas &c, const MmuRubModel &m) {
        const Rect16 in = ui::panel(c, mmu_rub_page::status, {});
        const int16_t lv = style::line_h(style::font_value);
        const Rect16 top = layout::top(in, lv);
        ui::label(c, top, ui::raw(m.cycle.data()), style::font_value, style::text_strong);
        ui::label(c, top, ui::raw(m.heard.data()), style::font_body, style::text_strong, Align_t::RightCenter());
        const Rect16 second = layout::below(in, lv, style::gap_s);
        ui::label(c, second, m.phase, style::font_body, style::text);
        ui::label(c, second, ui::raw(m.left.data()), style::font_body, style::text_soft, Align_t::RightCenter());
        ui::button(c, mmu_rub_page::rub, { .label = ui::tr(N_("I hear rubbing")), .icon = &img::music_16x16, .look = ui::Look::primary, .font = style::font_title },
            ui::state(m.chrome.focus, MmuRubModel::tag_rub, m.enabled[MmuRubModel::tag_rub]));
    }

    /// Après : les nombres et la bobine en titre ; le verdict (repère de son ton), une ligne par phase, les frottements
    /// entendus
    void draw_after(ui::Canvas &c, const MmuRubModel &m) {
        const Rect16 in = ui::panel(c, mmu_rub_page::body, { .title = ui::raw(m.counts.data()), .note = ui::raw(m.slot.data()) });
        const int16_t lt = style::line_h(style::font_title);
        const Rect16 head = layout::top(in, lt);
        ui::tone_icon(c, point_i16_t { head.Left(), int16_t(head.Top() + (lt - style::icon) / 2) }, m.tone);
        ui::label(c, layout::after(head, style::icon, style::gap_s), m.verdict, style::font_title, style::text_strong);

        const Rect16 rows = layout::below(in, lt, style::gap_s);
        for (uint8_t i = 0; i < m.phases.size(); ++i) {
            const MmuRubModel::PhaseLine &p = m.phases[i];
            const Rect16 row = layout::text_line(rows, i, style::font_body, 0);
            if (p.irregular) {
                ui::tone_icon(c, point_i16_t { row.Left(), row.Top() }, style::Tone::warning);
            }
            const Rect16 text = layout::after(row, style::icon, style::gap_s);
            ui::label(c, text, p.name, style::font_body, style::text);
            ui::label(c, text, ui::raw(p.range.data()), style::font_body, style::text_strong, Align_t::RightCenter());
        }
        // Les frottements entendus et leur phase : deux lignes
        const Rect16 rubs = layout::join(layout::text_line(rows, 3, style::font_body, 0), layout::text_line(rows, 4, style::font_body, 0));
        ui::paragraph(c, rubs, ui::raw(m.rubs.data()), style::font_body, style::text_soft, 2);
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
    ui::note(c, layout::note(MmuRubModel::note_lines), ui::raw(m.note.data()), m.note_tone, MmuRubModel::note_lines);

    const ui::ButtonSpec action = m.busy ? ui::ButtonSpec { .label = ui::tr(N_("Cancel")), .icon = &img::cancel_16x16, .look = ui::Look::outline }
                                         : ui::ButtonSpec { .label = ui::tr(N_("Start")), .icon = &img::print_16x16, .look = ui::Look::primary };
    ui::button(c, mmu_rub_page::target(T::tag_action), action, ui::state(m.chrome.focus, T::tag_action, m.enabled[T::tag_action]));
    ui::button(c, mmu_rub_page::target(T::tag_cycles), { .label = ui::raw(m.cycles.data()), .icon = &img::cycle_16x16 }, ui::state(m.chrome.focus, T::tag_cycles, m.enabled[T::tag_cycles]));
    if (m.speed) {
        ui::button(c, mmu_rub_page::target(T::tag_speed), { .label = ui::tr(N_("Pulley speed")), .icon = &img::speed_16x16 }, ui::state(m.chrome.focus, T::tag_speed));
    }
}

} // namespace od3d
