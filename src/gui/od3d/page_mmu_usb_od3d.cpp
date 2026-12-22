/// @file
#include "page_mmu_usb_od3d.hpp"

namespace od3d {

void draw_mmu_usb(ui::Canvas &c, const MmuUsbModel &m) {
    namespace p = mmu_usb_page;
    using T = MmuUsbModel::Tag;
    c.background(ui::Ground::page);

    ui::paragraph(c, p::info, m.info, style::font_body, style::text_soft, 2);
    ui::steps(c, p::steps, std::span(m.steps).first(m.step_count));
    if (m.bar) {
        ui::bar(c, p::bar, m.percent);
    }
    ui::note(c, layout::note(MmuUsbModel::note_lines), ui::raw(m.state.data()), m.tone, MmuUsbModel::note_lines);

    if (m.install) {
        ui::button(c, p::button(T::tag_install, true), { .label = m.retry ? ui::tr(N_("Retry")) : ui::tr(N_("Install")), .look = ui::Look::primary },
            ui::state(m.chrome.focus, T::tag_install, m.enabled[T::tag_install]));
    }
    // Une seule action principale : « Installer » jusqu'à la vérification, puis « Terminer »
    const bool gives_up = m.waiting && m.install && !m.verified;
    ui::button(c, p::button(T::tag_action, m.install), { .label = gives_up ? ui::tr(N_("Cancel")) : m.waiting ? ui::tr(N_("Finish")) : ui::tr(N_("Close")), .look = m.waiting && !gives_up ? ui::Look::primary : ui::Look::outline },
        ui::state(m.chrome.focus, T::tag_action, m.enabled[T::tag_action]));
}

} // namespace od3d
