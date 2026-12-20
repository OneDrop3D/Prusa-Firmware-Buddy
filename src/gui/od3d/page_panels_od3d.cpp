/// @file
#include "page_panels_od3d.hpp"

namespace od3d {

void draw_panels(ui::Canvas &c, const PanelsModel &m) {
    c.background(ui::Ground::page);
    for (uint8_t p = 0; p < PanelsModel::count; ++p) {
        const PanelsModel::Panel &panel = m.panel[p];
        if (!c.touches(panels::panel(p))) {
            continue;
        }
        ui::panel(c, panels::panel(p), { .title = panel.title, .note = panel.note, .note_tone = panel.note_tone });
        for (uint8_t i = 0; i < panel.cells && i < panel.cell.size(); ++i) {
            const PanelsModel::Cell &k = panel.cell[i];
            const Rect16 r = panels::cell(p, panel.columns, k.first, k.span);
            if (k.text) {
                ui::label(c, r, k.label, ui::fit(c, k.label, r.Width()), k.muted ? style::text_muted : style::text_strong, Align_t::Center());
                continue;
            }
            ui::button(c, r, { .label = k.label, .icon = k.icon, .spool = k.has_spool ? &k.spool : nullptr, .look = k.look, .accessory = k.accessory }, ui::state(m.chrome.focus, panels::tag(p, i), k.enabled));
        }
    }
}

} // namespace od3d
