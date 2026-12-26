/// @file
#include "page_mmu_speed_od3d.hpp"

namespace od3d {

namespace {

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

    constexpr int16_t lh = style::line_h(style::font_body);
    constexpr auto line = [](Rect16 r, int16_t top, style::FontRole f) { return Rect16(int16_t(r.Left() + style::pad), top, uint16_t(r.Width() - 2 * style::pad), style::line_h(f)); };

    // La vitesse : celle de Prusa sur la ligne de l'étiquette, la vitesse gardée en grand, le gain mesuré à droite
    constexpr Rect16 label = line(p::speed, style::middle(p::speed, lh + style::line_h(style::font_value), style::font_body, style::font_value), style::font_body);
    constexpr Rect16 value = line(p::speed, int16_t(label.Top() + lh), style::font_value), gain = layout::bottom(value, lh);
    ui::panel(c, p::speed, {});
    ui::label(c, label, ui::tr(N_("Filament speed inside the MMU")), style::font_body, style::text_muted);
    ui::label(c, label, ui::raw(m.prusa.data()), style::font_body, style::text_muted, Align_t::RightCenter());
    ui::label(c, value, ui::raw(m.speed.data()), style::font_value, m.faster ? style::accent : style::text_strong);
    ui::label(c, gain, ui::raw(m.gain.data()), style::font_body, style::text_soft, Align_t::RightCenter());

    // Les paliers : une colonne par cycle, sa vitesse (la vérification en accent) et sa durée
    constexpr Rect16 title = line(p::levels, style::middle(p::levels, 2 * lh + style::gap_s + style::line_h(style::font_title), style::font_body, style::font_title), style::font_body);
    constexpr Rect16 speeds = line(p::levels, int16_t(title.Top() + lh + style::gap_s), style::font_body), times = line(p::levels, int16_t(speeds.Top() + lh), style::font_title);
    ui::panel(c, p::levels, {});
    ui::label(c, title, ui::tr(N_("Tests (mm/s), time (s), then a check")), style::font_body, style::text_muted);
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

    draw_note(c, m.note.data(), MmuSpeedModel::note_lines, m.tone);

    using T = MmuSpeedModel::Tag;
    const ui::ButtonSpec action = m.busy ? ui::ButtonSpec { .label = ui::tr(N_("Cancel")), .icon = &img::cancel_16x16, .look = ui::Look::outline }
                                         : ui::ButtonSpec { .label = ui::tr(N_("Start")), .icon = &img::print_16x16, .look = ui::Look::primary };
    ui::button(c, layout::footer_button(T::tag_action), action, ui::state(m.chrome.focus, T::tag_action, m.enabled[T::tag_action]));
    ui::button(c, layout::footer_button(T::tag_slot), { .label = ui::raw(m.slot.data()) }, ui::state(m.chrome.focus, T::tag_slot, m.enabled[T::tag_slot]));
    ui::button(c, layout::footer_button(T::tag_prusa), { .label = ui::tr(N_("Prusa value")), .icon = &img::arrow_left_16x16, .look = ui::Look::outline }, ui::state(m.chrome.focus, T::tag_prusa, m.enabled[T::tag_prusa]));
}

} // namespace od3d
