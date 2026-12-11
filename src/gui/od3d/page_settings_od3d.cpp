/// @file
#include "page_settings_od3d.hpp"

namespace od3d {

void draw_settings(ui::Canvas &c, const SettingsModel &m) {
    c.background(ui::Ground::page);
    for (uint8_t i = 0; i < m.count && i < m.blocks.size(); ++i) {
        const SettingsModel::Block &b = m.blocks[i];
        ui::tile(c, settings_block(i), { .icon = b.icon, .tile = *b.tile, .title = b.title, .subtitle = b.state, .subtitle_tone = b.tone }, ui::state(m.chrome.focus, i, b.enabled));
    }
}

} // namespace od3d
