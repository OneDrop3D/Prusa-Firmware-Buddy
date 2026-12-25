/// @file
#include "page_settings_od3d.hpp"

#include <algorithm>

namespace od3d {

void draw_settings(ui::Canvas &c, const SettingsModel &m) {
    c.background(ui::Ground::page);
    const uint8_t n = uint8_t(std::min<size_t>(m.count, m.blocks.size()));
    // Une police pour les 12 titres : normale si l'un ne tient pas en gras (« Imprimiendo », « Probíhá tisk »)
    bool plain = false;
    for (uint8_t i = 0; i < n && !plain; ++i) {
        plain = ui::fit(c, m.blocks[i].title, ui::tile_text(settings_block(i)).Width()) != style::font_title;
    }
    for (uint8_t i = 0; i < n; ++i) {
        const SettingsModel::Block &b = m.blocks[i];
        ui::tile(c, settings_block(i), { .icon = b.icon, .tile = *b.tile, .title = b.title, .subtitle = b.state, .subtitle_tone = b.tone, .plain = plain }, ui::state(m.chrome.focus, i, b.enabled));
    }
}

} // namespace od3d
