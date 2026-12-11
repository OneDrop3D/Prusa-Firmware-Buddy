/// @file
#include "page_shelf_od3d.hpp"

#include <algorithm>
#include <iterator>

namespace od3d {

namespace {

    /// Texte d'un état sur la carte : la chargée le dit par l'anneau et le repère, son état en texte fort (l'accent sur
    /// le relief n'atteint pas 4,5:1) ; bientôt vide dans son ton ; le reste estompé
    Color state_color(const ShelfModel::Card &k) {
        return k.tone == style::Tone::accent ? style::text_strong : k.tone == style::Tone::neutral ? style::text_muted
                                                                                                    : style::tone_text(k.tone);
    }

    void card(ui::Canvas &c, Rect16 place, const ShelfModel::Card &k, uint8_t n, bool two_rows, ui::State st) {
        if (!c.touches(place)) {
            return;
        }
        static constexpr const char *numbers[] = { "1", "2", "3", "4", "5", "6", "7", "8" };
        const Rect16 r = shelf::card(place, k.loaded);
        const ui::Skin s = ui::skin(k.loaded ? ui::Look::raised : ui::Look::card, st, c.ground());
        ui::body(c, r, s);
        const bool on = !st.disabled;
        const Color strong = on ? (k.look.filament ? style::text_strong : style::text_muted) : style::text_faint;
        const Color state = on ? state_color(k) : style::text_faint;
        const Color number = on ? (k.loaded ? style::text : style::text_muted) : style::text_faint;
        const std::optional<Color> ring = k.loaded ? std::optional<Color>(style::accent) : std::nullopt;
        const ui::Text material = ui::raw(k.material.data());
        const ui::Text state_text = ui::raw(k.state.data());
        const ui::Text number_text = ui::raw(numbers[n % std::size(numbers)]);

        if (two_rows) {
            // Deux rangées (INDX, 6 à 8 têtes) : bobine à gauche, « n MATIÈRE » et l'état à droite
            const point_i16_t at { int16_t(r.Left() + style::pad_s), int16_t(r.Top() + (r.Height() - style::spool_l) / 2) };
            c.spool(at, k.look, style::spool_l, ring);
            const int16_t lh = style::line_h(style::font_body);
            const Rect16 text = layout::after(r, style::pad_s + style::spool_l, style::pad_s);
            const Rect16 first(text.Left(), int16_t(r.Top() + r.Height() / 2 - lh), uint16_t(text.Width() - style::gap_s), lh);
            const int16_t num_w = 2 * style::char_w(style::font_body);
            ui::label(c, layout::left(first, num_w), number_text, style::font_body, number);
            ui::label(c, layout::after(first, num_w, 0), material, style::font_body, strong);
            ui::label(c, Rect16(first.Left(), int16_t(first.Top() + lh), first.Width(), lh), state_text, style::font_body, state);
        } else {
            ui::label(c, layout::text_line(r, 0, style::font_body, style::gap_s), number_text, style::font_body, number);
            const point_i16_t at { int16_t(r.Left() + (r.Width() - style::spool_xxl) / 2), int16_t(r.Top() + style::pad_s) };
            c.spool(at, k.look, style::spool_xxl, ring);
            const Rect16 mat(r.Left(), int16_t(at.y + style::spool_xxl + style::gap_s), r.Width(), style::line_h(style::font_title));
            ui::label(c, mat, material, style::font_title, strong, Align_t::Center());
            const Rect16 below(r.Left(), int16_t(mat.Top() + mat.Height()), r.Width(), style::line_h(style::font_body));
            ui::label(c, below, state_text, style::font_body, state, Align_t::Center());
        }
        if (k.loaded) {
            c.fill(layout::centered(layout::bottom(layout::inset(r, style::pad_s), style::marker_h), style::marker_w, style::marker_h), style::accent);
        }
    }

} // namespace

void draw_shelf(ui::Canvas &c, const ShelfModel &m) {
    c.background(ui::Ground::page);
    const bool pick = !m.help.empty();
    if (pick) {
        ui::note(c, shelf::help, m.help, style::Tone::neutral, 1);
    }
    const uint8_t tools = std::clamp<uint8_t>(m.tools, 1, ShelfModel::max_cards);
    const bool two_rows = layout::spool_grid(tools).rows > 1;
    for (uint8_t i = 0; i < tools; ++i) {
        const ShelfModel::Card &k = m.cards[i];
        card(c, shelf::slot(pick, tools, i), k, i, two_rows, ui::state(m.chrome.focus, uint8_t(ShelfModel::tag_card0 + i), k.enabled));
    }
    for (uint8_t i = 0; i < m.shortcut_count && i < m.shortcuts.size(); ++i) {
        const ShelfModel::Shortcut &s = m.shortcuts[i];
        ui::tile(c, shelf::shortcut(i), { .icon = s.icon, .tile = *s.tile, .title = s.title, .subtitle = s.subtitle },
            ui::state(m.chrome.focus, uint8_t(ShelfModel::tag_shortcut0 + i), s.enabled));
    }
}

} // namespace od3d
