/// @file
#include "page_themes_od3d.hpp"

namespace od3d {

namespace {
    using Tile = ThemesModel::Tile;

    /// Le nom d'un thème, puis le trait de son accent ; ou celui d'une catégorie, puis son nombre de thèmes ou le thème en place :
    /// ensemble au milieu de la hauteur de r
    void tile_text(ui::Canvas &c, Rect16 r, const Tile &t, bool low, bool stacked, const ui::Skin &skin) {
        constexpr int16_t lh = style::line_h(style::font_body);
        const style::FontRole font = low ? style::font_body : ui::fit(c, t.title, r.Width());
        const int16_t h = style::line_h(font);
        const uint8_t lines = low && ui::width(c.frame().chars(t.title), font) > r.Width() ? 2 : 1;
        const bool theme = t.kind == Tile::Kind::theme, sub = !theme && r.Height() >= (lines + 1) * lh + style::pad; // « Équipe / de France » dans la plus petite tuile : seul
        const int16_t gap = low ? style::ring : style::gap_s, under = theme ? gap + style::marker_h : sub ? lh : 0;
        const int16_t top = theme ? int16_t(r.Top() + (r.Height() - lines * h - under - style::ink_top(font)) / 2) : style::middle(r, lines * h + under, font, sub ? style::font_body : font);
        const Align_t align = stacked ? Align_t::Center() : Align_t::LeftCenter();
        ui::paragraph(c, Rect16(r.Left(), top, r.Width(), uint16_t(lines * h)), t.title, font, t.dimmed ? style::text_faint : skin.fg, lines, align);
        const Rect16 below(r.Left(), int16_t(top + lines * h), r.Width(), lh);
        if (theme) {
            const Rect16 mark(int16_t(r.Left() + (stacked ? (r.Width() - style::marker_w) / 2 : 0)), int16_t(below.Top() + gap), style::marker_w, style::marker_h);
            c.round(mark, style::pill(style::marker_h), t.accent);
        } else if (sub) {
            ui::label(c, below, t.subtitle, style::font_body, skin.fg_soft, align);
        }
    }

    void theme_tile(ui::Canvas &c, Rect16 body, const Tile &t, int16_t word_w, ui::State st) {
        if (!c.touches(body)) {
            return;
        }
        if (t.kind == Tile::Kind::tool) {
            if (t.accessory != ui::Accessory::none) { // un réglage oui/non : l'interrupteur à droite, comme dans une liste
                ui::row(c, body, { .label = t.title, .accessory = t.accessory }, st, ui::Edge::single);
            } else if (body.Width() < theme_tile_w) { // étroite : l'icône et le titre sur deux lignes
                ui::button(c, body, { .label = t.title, .icon = t.icon, .look = ui::Look::card }, st);
            } else {
                ui::tile(c, body, { .icon = t.icon, .title = t.title, .subtitle = t.subtitle, .plain = themes_low(body) }, st);
            }
            return;
        }
        const ui::Skin skin = ui::skin(t.current ? ui::Look::selected : ui::Look::card, st, c.ground());
        ui::body(c, body, skin);
        // Sous la vignette (fenêtre directe de l'écran) : le puits, le temps qu'elle arrive
        c.round(themes_preview(body, word_w), style::radius_small, style::thumb_back);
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
