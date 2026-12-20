/// @file
#include "page_mmu_usb_od3d.hpp"

namespace od3d {

void draw_mmu_usb(ui::Canvas &c, const MmuUsbModel &m) {
    namespace p = mmu_usb_page;
    using T = MmuUsbModel::Tag;
    c.background(ui::Ground::page);

    // Le mode d'emploi, une ligne de texte par '\n', de toute la largeur
    const int16_t lh = style::line_h(style::font_body);
    const char *line = m.info.data();
    for (Rect16 r = layout::top(p::body, lh); *line && r.Height() == lh && r.Bottom() < p::bar.Top(); r = Rect16(r.Left(), int16_t(r.Top() + lh), r.Width(), r.Height())) {
        ui::label(c, r, ui::raw(line), style::font_body, style::text_soft);
        while (*line && *line != '\n') {
            ++line;
        }
        line += *line == '\n';
    }

    if (m.bar) {
        ui::bar(c, p::bar, m.percent);
    }
    ui::note(c, layout::note(MmuUsbModel::note_lines), ui::raw(m.state.data()), style::Tone::neutral, MmuUsbModel::note_lines);

    if (m.install) {
        ui::button(c, p::button(T::tag_install, true), { .label = m.retry ? ui::tr(N_("Retry")) : ui::tr(N_("Install")), .look = ui::Look::primary },
            ui::state(m.chrome.focus, T::tag_install, m.enabled[T::tag_install]));
    }
    // Une seule action principale : à côté d'« Installer », « Terminer » (qui abandonne) est un repli
    ui::button(c, p::button(T::tag_action, m.install), { .label = m.waiting ? ui::tr(N_("Finish")) : ui::tr(N_("Close")), .look = m.waiting && !m.install ? ui::Look::primary : ui::Look::outline },
        ui::state(m.chrome.focus, T::tag_action, m.enabled[T::tag_action]));
}

} // namespace od3d
