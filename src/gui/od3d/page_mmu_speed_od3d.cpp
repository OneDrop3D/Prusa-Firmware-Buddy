/// @file
#include "page_mmu_speed_od3d.hpp"

namespace od3d {

namespace {

    /// La ligne sous le titre d'un panneau, haute d'une police f
    Rect16 line_below_head(Rect16 panel, style::FontRole f, int16_t lines_before = 0) {
        const Rect16 head = ui::panel_head(panel);
        const int16_t y = int16_t(head.Top() + head.Height() + style::gap_s + lines_before);
        return Rect16(head.Left(), y, head.Width(), style::line_h(f));
    }

    Color cycle_color(MmuSpeedModel::Cycle k) {
        using K = MmuSpeedModel::Cycle;
        return k == K::passed ? style::text_strong : k == K::failed ? style::text_danger
            : k == K::running                                       ? style::accent
                                                                    : style::text_faint;
    }

} // namespace

void draw_mmu_speed(ui::Canvas &c, const MmuSpeedModel &m) {
    namespace p = mmu_speed_page;
    c.background(ui::Ground::page);

    // La vitesse : celle de Prusa dans le titre, la vitesse gardée en grand, le gain mesuré à droite
    ui::panel(c, p::speed, { .title = ui::tr(N_("Filament speed inside the MMU")), .note = ui::raw(m.prusa.data()) });
    const Rect16 value = line_below_head(p::speed, style::font_value);
    ui::label(c, value, ui::raw(m.speed.data()), style::font_value, m.faster ? style::accent : style::text_strong);
    ui::label(c, layout::bottom(value, style::line_h(style::font_body)), ui::raw(m.gain.data()), style::font_body, style::text_soft, Align_t::RightCenter());

    // Les paliers : une colonne par cycle, sa vitesse (la vérification en accent) et sa durée
    ui::panel(c, p::levels, { .title = ui::tr(N_("Tests (mm/s), time (s), then a check")) });
    const Rect16 speeds = line_below_head(p::levels, style::font_body);
    const Rect16 times = line_below_head(p::levels, style::font_title, style::line_h(style::font_body));
    for (uint8_t i = 0; i < m.cycles && i < MmuSpeedModel::max_cycles; ++i) {
        const bool check = i + 1 == m.cycles;
        Rect16 level = layout::column(speeds, m.cycles, i, 0);
        if (m.cycle[i] == MmuSpeedModel::Cycle::failed) { // pas la couleur seule
            ui::tone_icon(c, point_i16_t { int16_t(level.Left() + style::gap_s), level.Top() }, style::Tone::danger);
            level = layout::after(level, style::icon, style::gap_s);
        }
        ui::label(c, level, ui::raw(m.level[i].data()), style::font_body, check ? style::accent : style::text_muted, Align_t::Center());
        ui::label(c, layout::column(times, m.cycles, i, 0), ui::raw(m.time[i].data()), style::font_title, cycle_color(m.cycle[i]), Align_t::Center());
    }

    ui::note(c, layout::note(MmuSpeedModel::note_lines), ui::raw(m.note.data()), m.tone, MmuSpeedModel::note_lines);

    using T = MmuSpeedModel::Tag;
    const ui::ButtonSpec action = m.busy ? ui::ButtonSpec { .label = ui::tr(N_("Cancel")), .icon = &img::cancel_16x16, .look = ui::Look::outline }
                                         : ui::ButtonSpec { .label = ui::tr(N_("Start")), .icon = &img::print_16x16, .look = ui::Look::primary };
    ui::button(c, layout::footer_button(T::tag_action), action, ui::state(m.chrome.focus, T::tag_action, m.enabled[T::tag_action]));
    ui::button(c, layout::footer_button(T::tag_slot), { .label = ui::raw(m.slot.data()) }, ui::state(m.chrome.focus, T::tag_slot, m.enabled[T::tag_slot]));
    ui::button(c, layout::footer_button(T::tag_prusa), { .label = ui::tr(N_("Prusa value")), .icon = &img::arrow_left_16x16, .look = ui::Look::outline }, ui::state(m.chrome.focus, T::tag_prusa, m.enabled[T::tag_prusa]));
}

} // namespace od3d
