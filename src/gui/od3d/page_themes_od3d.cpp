/// @file
#include "page_themes_od3d.hpp"

namespace od3d {

namespace {
    using Tile = ThemesModel::Tile;

    /// Le nom d'un thème, puis le trait de son accent ; ou celui d'une catégorie, puis son nombre de thèmes ou le thème en place,
    /// en entier (« Michael / Schumacher ») ou pas du tout : ensemble au milieu de la hauteur de r
    void tile_text(ui::Canvas &c, Rect16 r, const Tile &t, bool low, bool stacked, const ui::Skin &skin) {
        constexpr int16_t lh = style::line_h(style::font_body);
        const style::FontRole font = low ? style::font_body : ui::fit(c, t.title, r.Width());
        const int16_t h = style::line_h(font);
        const uint8_t lines = ui::width(c.frame().chars(t.title), font) > r.Width() ? 2 : 1;
        const bool theme = t.kind == Tile::Kind::theme;
        const std::span<const char> line = c.frame().chars(t.subtitle);
        const uint8_t needed = theme ? 0 : ui::line_count({ line.data(), line.size() }, r.Width());
        const uint8_t sub = lines * h + needed * lh <= r.Height() - style::pad_s ? needed : 0;
        const int16_t gap = low ? style::ring : style::gap_s, under = theme ? gap + style::marker_h : sub * lh;
        const int16_t top = theme ? int16_t(r.Top() + (r.Height() - lines * h - under - style::ink_top(font)) / 2) : style::middle(r, lines * h + under, font, sub ? style::font_body : font);
        const Align_t align = stacked ? Align_t::Center() : Align_t::LeftCenter();
        ui::paragraph(c, Rect16(r.Left(), top, r.Width(), uint16_t(lines * h)), t.title, font, t.dimmed ? style::text_faint : skin.fg, lines, align);
        const Rect16 below(r.Left(), int16_t(top + lines * h), r.Width(), uint16_t(std::max<int16_t>(sub, 1) * lh));
        if (theme) {
            const Rect16 mark(int16_t(r.Left() + (stacked ? (r.Width() - style::marker_w) / 2 : 0)), int16_t(below.Top() + gap), style::marker_w, style::marker_h);
            c.round(mark, style::pill(style::marker_h), t.accent);
        } else if (sub) {
            ui::paragraph(c, below, t.subtitle, style::font_body, skin.fg_soft, sub, align);
        }
    }

    void theme_tile(ui::Canvas &c, Rect16 body, const Tile &t, int16_t word_w, ui::State st) {
        if (!c.touches(body)) {
            return;
        }
        if (t.accessory != ui::Accessory::none) { // un réglage oui/non : l'interrupteur à droite, comme dans une liste
            ui::row(c, body, { .label = t.title, .accessory = t.accessory }, st, ui::Edge::single);
            return;
        }
        if (t.kind == Tile::Kind::tool && !themes_narrow(body)) {
            ui::tile(c, body, { .icon = t.icon, .title = t.title, .subtitle = t.subtitle, .plain = themes_low(body) }, st);
            return;
        }
        const ui::Skin skin = ui::skin(t.current ? ui::Look::selected : ui::Look::card, st, c.ground());
        ui::body(c, body, skin);
        const Rect16 preview = themes_preview(body, word_w);
        if (t.icon) { // un outil dans une case étroite, comme ses voisines : sa tuile d'icône au milieu de la place d'un aperçu
            Rect16 square = layout::centered(preview, style::icon_tile, style::icon_tile);
            square = Rect16(std::max<int16_t>(square.Left(), body.Left() + style::pad), square.Top(), square.Width(), square.Height());
            c.round(square, style::radius_small, style::tile);
            c.icon(layout::centered(square, t.icon->w, t.icon->h).TopLeft(), *t.icon, skin.icon);
        } else {
            // Sous la vignette (fenêtre directe de l'écran) : le puits, le temps qu'elle arrive
            c.round(preview, style::radius_small, style::thumb_back);
        }
        tile_text(c, themes_text(body, word_w), t, themes_low(body), themes_stacked(body), skin);
    }
} // namespace

void draw_themes(ui::Canvas &c, const ThemesModel &m) {
    c.background(ui::Ground::page);
    const uint8_t n = std::min<uint8_t>(m.count, ThemesModel::max_tiles);
    for (uint8_t i = 0; i < n; ++i) {
        theme_tile(c, themes_tile(i, n), m.tiles[i], m.word_w, ui::state(m.chrome.focus, i, !m.tiles[i].off));
    }
}

} // namespace od3d
