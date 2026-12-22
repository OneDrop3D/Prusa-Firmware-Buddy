/// @file
#include "page_themes_od3d.hpp"

namespace od3d {

namespace {
    using Tile = ThemesModel::Tile;

    /// Lignes que prend le titre : une s'il tient, sinon deux (coupé aux espaces ; puis « ... »)
    uint8_t title_lines(ui::Canvas &c, const ui::Text &title, style::FontRole font, uint16_t width, uint8_t max_lines) {
        return max_lines > 1 && ui::glyphs(c.frame().chars(title)) * style::char_w(font) > width ? 2 : 1;
    }

    /// Le texte d'une tuile, centré dans la hauteur de text : le titre (sur deux lignes au plus en grille serrée et pour un
    /// outil ; en grille serrée toujours en police normale, la même pour toutes les tuiles), puis le trait de l'accent d'un
    /// thème, ou la ligne d'une catégorie (nombre de thèmes, thème actuel) ou d'un outil (son icône devant)
    void tile_text(ui::Canvas &c, Rect16 text, const Tile &t, uint8_t max_lines, bool dense, const ui::Skin &skin) {
        const style::FontRole font = dense ? style::font_body : ui::fit(c, t.title, text.Width());
        const uint8_t lines = title_lines(c, t.title, font, text.Width(), max_lines);
        const int16_t title_h = lines * style::line_h(font);
        const bool theme = t.kind == Tile::Kind::theme;
        const int16_t below = theme ? style::gap_s + style::marker_h : t.subtitle.empty() && !t.icon ? 0 : style::line_h(style::font_body); // LED du thème : le titre seul, au milieu
        const int16_t top = text.Top() + std::max(0, (text.Height() - title_h - below) / 2);
        const Rect16 name(text.Left(), top, text.Width(), title_h);
        ui::paragraph(c, name, t.title, font, t.dimmed ? style::text_faint : skin.fg, lines);
        if (theme) {
            c.round(Rect16(text.Left(), name.Bottom() + 1 + style::gap_s, style::marker_w, style::marker_h), style::pill(style::marker_h), t.accent);
            return;
        }
        Rect16 sub(text.Left(), name.Bottom() + 1, text.Width(), style::line_h(style::font_body));
        if (t.icon) {
            c.icon(point_i16_t { sub.Left(), sub.Top() }, *t.icon, skin.icon);
            sub = layout::after(sub, style::icon, style::gap_s);
        }
        const Color fg = t.tone == style::Tone::neutral ? skin.fg_soft : style::tone_text(t.tone);
        ui::label(c, sub, t.subtitle, style::font_body, fg);
    }

    void theme_tile(ui::Canvas &c, Rect16 body, const Tile &t, uint8_t word_chars, ui::State st) {
        if (!c.touches(body)) {
            return;
        }
        const ui::Skin skin = ui::skin(t.current ? ui::Look::selected : ui::Look::card, st, c.ground());
        ui::body(c, body, skin);
        if (t.kind == Tile::Kind::tool) {
            Rect16 text = layout::inset(body, style::pad_s);
            if (t.accessory != ui::Accessory::none) { // un réglage oui/non : l'interrupteur à droite, comme dans une liste
                const int16_t aw = ui::accessory_w(t.accessory);
                ui::accessory(c, point_i16_t { int16_t(text.Left() + text.Width() - aw), int16_t(text.Top() + text.Height() / 2) }, t.accessory, st);
                text = layout::before(text, aw, style::gap_s);
            }
            tile_text(c, text, t, 2, themes_place(body) == ThemesPlace::dense, skin);
            return;
        }
        // Sous la vignette (fenêtre directe de l'écran) : le puits, le temps qu'elle arrive
        c.round(themes_preview(body, word_chars), style::radius_small, style::thumb_back);
        const bool dense = themes_place(body) == ThemesPlace::dense;
        tile_text(c, themes_text(body, word_chars), t, dense ? 2 : 1, dense, skin);
    }
} // namespace

void draw_themes(ui::Canvas &c, const ThemesModel &m) {
    c.background(ui::Ground::page);
    const uint8_t n = std::min<uint8_t>(m.count, ThemesModel::max_tiles);
    for (uint8_t i = 0; i < n; ++i) {
        theme_tile(c, themes_tile(i, n), m.tiles[i], m.word_chars, ui::state(m.chrome.focus, i, !m.tiles[i].off));
    }
}

} // namespace od3d
