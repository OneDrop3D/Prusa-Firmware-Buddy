/// @file
#include "page_mmu_usb_od3d.hpp"

namespace od3d {

void draw_mmu_usb(ui::Canvas &c, const MmuUsbModel &m) {
    namespace p = mmu_usb_page;
    using T = MmuUsbModel::Tag;
    c.background(ui::Ground::page);

    // Une carte : ce qui se passe, puis les gestes, au milieu de la hauteur
    if (c.touches(p::body)) {
        ui::panel(c, p::body, {});
        const Rect16 in = ui::panel_inner(p::body, false);
        const std::span<const char> words = c.frame().chars(m.info);
        const int16_t info_h = int16_t(std::min<int>(ui::line_count({ words.data(), words.size() }, in.Width()), 2) * style::line_h(style::font_body));
        const int16_t h = int16_t(info_h + style::gap_s + p::steps_h(m.step_count));
        const Rect16 block(in.Left(), style::middle(p::body, h, style::font_body, style::font_body), in.Width(), uint16_t(h));
        ui::paragraph(c, layout::top(block, info_h), m.info, style::font_body, style::text_soft);
        ui::steps(c, layout::below(block, info_h, style::gap_s), std::span(m.steps).first(m.step_count));
    }
    // L'état ; pendant l'écriture, comme une mesure : l'anneau et la barre
    draw_note(c, m.state.data(), MmuUsbModel::note_lines, m.tone, m.bar, int8_t(m.percent));

    if (m.install) {
        ui::button(c, p::button(T::tag_install, true), m.retry ? ui::tr(N_("Retry")) : ui::tr(N_("Install")), ui::Look::primary, ui::state(m.chrome.focus, T::tag_install, m.enabled[T::tag_install]));
    }
    // Une seule action principale : « Installer » jusqu'à la vérification, puis « Terminer »
    const bool gives_up = m.waiting && m.install && !m.verified;
    ui::button(c, p::button(T::tag_action, m.install), gives_up ? ui::tr(N_("Cancel")) : m.waiting ? ui::tr(N_("Finish"))
                                                                                                   : ui::tr(N_("Close")),
        m.waiting && !gives_up ? ui::Look::primary : ui::Look::outline, ui::state(m.chrome.focus, T::tag_action, m.enabled[T::tag_action]));
}

} // namespace od3d
