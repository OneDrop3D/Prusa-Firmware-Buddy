/// @file
#include "page_shelf_od3d.hpp"

#include <algorithm>
#include <iterator>

namespace od3d {

namespace {

    /// Texte d'un état sur la carte : la chargée le dit par l'anneau et le repère, son état en texte fort (l'accent sur
    /// le relief n'atteint pas 4,5:1) ; bientôt vide dans son ton ; le reste en texte doux
    Color state_color(const ShelfModel::Card &k) {
        return k.tone == style::Tone::accent ? style::text_strong : k.tone == style::Tone::neutral ? style::text_soft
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
        const bool empty = !k.look.filament;
        const Color strong = on ? (empty ? style::text : style::text_strong) : style::text_faint;
        const Color state = on ? state_color(k) : style::text_faint;
        const Color number = on ? (k.loaded ? style::text : style::text_muted) : style::text_faint;
        const std::optional<Color> ring = k.loaded ? std::optional<Color>(style::accent) : std::nullopt;
        const ui::Text material = empty ? ui::tr(N_("Empty")) : ui::raw(k.material.data());
        const ui::Text state_text = empty ? ui::Text {} : ui::raw(k.state.data());
        const ui::Text loaded_text = ui::tr(N_("Loaded"));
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
            ui::label(c, Rect16(first.Left(), int16_t(first.Top() + lh), first.Width(), lh), k.loaded ? loaded_text : state_text, style::font_body, state);
        } else {
            ui::label(c, layout::text_line(r, 0, style::font_body, style::gap_s), number_text, style::font_body, number);
            const point_i16_t at { int16_t(r.Left() + (r.Width() - style::spool_xxl) / 2), int16_t(r.Top() + style::gap_chrome) };
            c.spool(at, k.look, style::spool_xxl, ring);
            const Rect16 mat(r.Left(), int16_t(at.y + style::spool_xxl + style::ring), r.Width(), style::line_h(style::font_title));
            ui::label(c, mat, material, style::font_title, strong, Align_t::Center());
            const Rect16 below(r.Left(), int16_t(mat.Top() + mat.Height()), r.Width(), style::line_h(style::font_body));
            if (k.tone == style::Tone::warning && on) {
                // Bientôt vide : le triangle devant le reste, jamais la couleur seule
                const int16_t text_w = int16_t(c.frame().chars(state_text).size()) * style::char_w(style::font_body);
                const Rect16 low = layout::centered(below, std::min<int16_t>(style::icon + style::ring + text_w, below.Width()), below.Height());
                ui::tone_icon(c, { low.Left(), low.Top() }, k.tone);
                ui::label(c, layout::after(low, style::icon, style::ring), state_text, style::font_body, state);
            } else {
                ui::label(c, below, state_text, style::font_body, state, Align_t::Center());
            }
            if (k.loaded) {
                ui::label(c, Rect16(r.Left(), int16_t(below.Top() + below.Height()), r.Width(), below.Height()), loaded_text, style::font_body, on ? style::text_strong : style::text_faint, Align_t::Center());
            }
        }
        if (k.loaded && two_rows) {
            c.fill(layout::centered(layout::bottom(layout::inset(r, style::pad_s), style::marker_h), style::marker_w, style::marker_h), style::accent);
        }
    }

    /// Les deux colonnes d'une paire : le fichier, la bobine
    constexpr Rect16 half(Rect16 r, uint8_t i) {
        return layout::column(r, 2, i, 0);
    }

    void pair_titles(ui::Canvas &c, Rect16 r) {
        ui::label(c, half(r, 0), ui::tr(N_("In the file")), style::font_body, style::text_soft, Align_t::Center());
        ui::label(c, half(r, 1), ui::tr(N_("Spool")), style::font_body, style::text_soft, Align_t::Center());
    }

    void pair(ui::Canvas &c, Rect16 r, const SpoolPair &p, ui::State st, bool chevron) {
        if (!c.touches(r)) {
            return;
        }
        ui::body(c, r, ui::skin(ui::Look::card, st, c.ground()));
        c.fill(Rect16(half(r, 1).Left(), r.Top(), style::line_w, r.Height()), style::line);
        for (uint8_t i = 0; i < 2; ++i) {
            const Rect16 in = layout::after(half(r, i), style::pad_s, 0);
            const Rect16 mark = layout::centered(layout::left(in, style::spool_m), style::spool_m, style::spool_m);
            if (i == 0) {
                file_dot(c, mark, p.file);
            } else {
                c.spool({ mark.Left(), mark.Top() }, p.look, style::spool_m);
            }
            const Rect16 text = layout::after(in, style::spool_m, style::gap_s);
            const Rect16 lines = layout::centered(text, text.Width(), 2 * style::line_h(style::font_body));
            ui::label(c, layout::row(lines, 2, 0, 0), ui::raw(i == 0 ? p.tool.data() : p.slot.data()), style::font_body, style::text_strong);
            ui::label(c, layout::row(lines, 2, 1, 0), ui::raw(i == 0 ? p.asked.data() : p.name.data()), style::font_body,
                i == 1 && p.warn ? style::tone_text(style::Tone::warning) : style::text_soft);
        }
        int16_t right = r.Left() + r.Width() - style::pad_s;
        if (chevron) {
            right -= ui::accessory_w(ui::Accessory::chevron);
            ui::accessory(c, { right, int16_t(r.Top() + r.Height() / 2) }, ui::Accessory::chevron, st);
            right -= style::pad_s;
        }
        if (p.warn) {
            // La ligne qui ne va pas : un contour et un triangle, pas seulement un mot jaune
            c.border(r, style::radius_for(r.Height()), style::warning, style::border_w);
            ui::tone_icon(c, { int16_t(right - style::icon), int16_t(r.Top() + (r.Height() - style::icon) / 2) }, style::Tone::warning);
        }
    }

} // namespace

void file_dot(ui::Canvas &c, Rect16 r, const std::optional<Color> &colour) {
    if (!c.touches(r)) {
        return;
    }
    if (colour) {
        c.round(r, style::pill(r.Height()), *colour);
    } else {
        c.text(r, ui::raw("?"), style::font_body, style::text_soft, Align_t::Center());
    }
    c.border(r, style::pill(r.Height()), style::text_muted, style::line_w); // un noir se voit sur la carte
}

void draw_spool_map(ui::Canvas &c, const SpoolMapModel &m) {
    c.background(ui::Ground::page);
    pair_titles(c, spool_map::titles);
    for (uint8_t i = 0; i < m.count && i < m.pairs.size(); ++i) {
        pair(c, spool_map::row(m.count, i), m.pairs[i], ui::state(m.chrome.focus, i), m.open);
    }
}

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
    if (m.pair) {
        pair_titles(c, shelf::pair_titles());
        pair(c, shelf::pair(), *m.pair, {}, false);
    }
    for (uint8_t i = 0; i < m.shortcut_count && i < m.shortcuts.size(); ++i) {
        const ShelfModel::Shortcut &s = m.shortcuts[i];
        ui::tile(c, shelf::shortcut(i), { .icon = s.icon, .tile = *s.tile, .title = s.title, .subtitle = s.subtitle, .accessory = s.opens ? ui::Accessory::chevron : ui::Accessory::none },
            ui::state(m.chrome.focus, uint8_t(ShelfModel::tag_shortcut0 + i), s.enabled));
    }
}

} // namespace od3d
