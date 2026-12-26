/// @file
#include "page_shelf_od3d.hpp"

#include <algorithm>
#include <iterator>

namespace od3d {

namespace {

    /// Texte d'un état sur la carte : bientôt vide dans son ton ; celui de la bobine chargée en texte fort (l'accent sur une
    /// carte n'atteint pas 4,5:1) ; le reste en texte doux
    Color state_color(const ShelfModel::Card &k) {
        return k.tone == style::Tone::accent ? style::text_strong : k.tone == style::Tone::neutral ? style::text_soft
                                                                                                    : style::tone_text(k.tone);
    }

    /// Toutes les cartes ont la même taille, la même place et le même gris (plus clair : la molette). La bobine chargée a en
    /// plus l'anneau et la barre de l'accent, dans la place vide des autres : rien ne bouge quand on charge
    void card(ui::Canvas &c, Rect16 r, const ShelfModel::Card &k, uint8_t n, uint8_t tools, ui::State st) {
        if (!c.touches(r)) {
            return;
        }
        static constexpr const char *numbers[] = { "1", "2", "3", "4", "5", "6", "7", "8" };
        const ui::Skin s = ui::skin(ui::Look::card, st, c.ground());
        ui::body(c, r, s);
        const bool on = !st.disabled, empty = !k.look.filament;
        const Color strong = on ? style::text_strong : style::text_faint, state = on ? state_color(k) : style::text_faint;
        const std::optional<Color> ring = k.loaded ? std::optional<Color>(style::accent) : std::nullopt;
        const ui::Text number = ui::raw(numbers[n % std::size(numbers)]);
        const ui::Text material = empty ? ui::tr(N_("Empty")) : ui::raw(k.material.data()), left = empty ? ui::Text {} : ui::raw(k.state.data());
        constexpr int16_t title_h = style::line_h(style::font_title), body_h = style::line_h(style::font_body);

        Rect16 bar = layout::bottom(layout::above(r, style::pad_s, 0), style::marker_h);
        if (layout::spool_grid(tools).rows > 1) {
            // INDX, 6 à 8 têtes : la bobine à gauche ; à droite, une ligne pour le numéro, la matière, le reste
            constexpr uint8_t d = style::spool_l - 2 * style::ring; // spool_l avec l'anneau
            const Rect16 disc = layout::centered(layout::left(layout::after(r, style::pad_s, 0), style::spool_l), d, d);
            c.spool(disc.TopLeft(), k.look, d, ring);
            const Rect16 text = layout::before(layout::after(r, style::pad_s + style::spool_l, style::pad_s), style::pad_s, 0);
            const int16_t y = style::middle(r, body_h + title_h + body_h, style::font_body, style::font_body);
            ui::label(c, Rect16(text.Left(), y, text.Width(), body_h), number, style::font_body, on ? style::text_muted : style::text_faint);
            ui::label(c, Rect16(text.Left(), int16_t(y + body_h), text.Width(), title_h), material, ui::fit(c, material, text.Width()), strong);
            ui::label(c, Rect16(text.Left(), int16_t(y + body_h + title_h), text.Width(), body_h), left, style::font_body, state);
        } else {
            // La bobine, son numéro dans le moyeu ; dessous, la matière et le reste. Remonté de ring : la barre respire
            constexpr uint8_t d = style::spool_xxl, hub_d = spool::hub_d(d);
            constexpr int16_t text_ink = title_h + style::ink_bottom(style::font_body) - style::ink_top(style::font_title);
            const Rect16 disc(int16_t(r.Left() + (r.Width() - d) / 2), int16_t(r.Top() + (r.Height() - d - style::pad_min - text_ink) / 2 - style::ring), d, d);
            c.spool(disc.TopLeft(), k.look, d, ring);
            if (tools > 1) { // une seule bobine : pas de numéro, comme sur l'accueil
                const Rect16 hub = layout::centered(disc, hub_d, hub_d);
                c.round(hub, style::pill(hub_d), s.fill);
                ui::label(c, hub, number, style::font_body, strong, Align_t::Center());
            }
            const Rect16 mat(r.Left(), int16_t(disc.Top() + d + style::pad_min - style::ink_top(style::font_title)), r.Width(), title_h);
            ui::label(c, layout::before(layout::after(mat, style::gap_s, 0), style::gap_s, 0), material, ui::fit(c, material, r.Width() - 2 * style::gap_s), strong, Align_t::Center());
            const Rect16 line(r.Left(), int16_t(mat.Top() + title_h), r.Width(), body_h);
            if (k.tone == style::Tone::warning && on) {
                // Bientôt vide : le triangle devant le reste, jamais la couleur seule
                constexpr int16_t beside = style::gap_s - style::line_w; // « ~119 g » reste à pad_s des bords
                const Rect16 low = layout::centered(line, std::min<int16_t>(style::icon + beside + ui::width(c.frame().chars(left)), line.Width()), line.Height());
                ui::tone_icon(c, low.TopLeft(), k.tone);
                ui::label(c, layout::after(low, style::icon, beside), left, style::font_body, state);
            } else {
                ui::label(c, line, left, style::font_body, state, Align_t::Center());
            }
            bar = Rect16(r.Left(), int16_t(line.Top() + body_h + style::gap_s), r.Width(), style::marker_h); // sous le reste, même sur une carte haute
        }
        if (k.loaded) {
            c.round(layout::centered(bar, style::marker_w, style::marker_h), style::pill(style::marker_h), style::accent);
        }
    }

    /// Les deux colonnes d'une paire : le fichier, la bobine
    constexpr Rect16 half(Rect16 r, uint8_t i) {
        return layout::column(r, 2, i, 0);
    }

    void pair_titles(ui::Canvas &c, Rect16 r) {
        constexpr int16_t to_text = style::pad + style::spool_m; // à l'aplomb des noms, dessous
        ui::label(c, layout::after(half(r, 0), to_text), ui::tr(N_("In the file")), style::font_body, style::text_soft);
        ui::label(c, layout::after(half(r, 1), to_text), ui::tr(N_("Spool")), style::font_body, style::text_soft);
    }

    void pair(ui::Canvas &c, Rect16 r, const SpoolPair &p, ui::State st, ui::Edge edge, bool chevron) {
        if (!c.touches(r)) {
            return;
        }
        ui::row(c, r, {}, st, edge); // la ligne d'une liste, vide
        c.fill(Rect16(half(r, 1).Left(), r.Top(), style::line_w, r.Height()), style::line);
        for (uint8_t i = 0; i < 2; ++i) {
            const Rect16 in = layout::after(half(r, i), style::pad, 0);
            const Rect16 mark = layout::centered(layout::left(in, style::spool_m), style::spool_m, style::spool_m);
            if (i == 0) {
                file_dot(c, mark, p.file);
            } else {
                c.spool({ mark.Left(), mark.Top() }, p.look, style::spool_m);
            }
            const Rect16 lines = layout::lines(layout::after(in, style::spool_m, style::pad_s), 2);
            ui::label(c, layout::row(lines, 2, 0, 0), ui::raw(i == 0 ? p.tool.data() : p.slot.data()), style::font_body, style::text_strong);
            ui::label(c, layout::row(lines, 2, 1, 0), ui::raw(i == 0 ? p.asked.data() : p.name.data()), style::font_body,
                i == 1 && p.warn ? style::tone_text(style::Tone::warning) : style::text_soft);
        }
        int16_t right = r.Left() + r.Width() - style::pad;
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
        const ui::Edge edge = ui::Edge((i == 0 ? uint8_t(ui::Edge::first) : 0) | (i + 1 == m.count ? uint8_t(ui::Edge::last) : 0));
        pair(c, spool_map::row(m.count, i), m.pairs[i], ui::state(m.chrome.focus, i), edge, m.open);
    }
}

void draw_shelf(ui::Canvas &c, const ShelfModel &m) {
    c.background(ui::Ground::page);
    const bool pick = !m.help.empty();
    if (pick) {
        ui::note(c, shelf::help, m.help, style::Tone::neutral, 1);
    }
    const uint8_t tools = std::clamp<uint8_t>(m.tools, 1, ShelfModel::max_cards);
    for (uint8_t i = 0; i < tools; ++i) {
        const ShelfModel::Card &k = m.cards[i];
        card(c, shelf::card(pick, m.shortcut_count, tools, i, m.pair), k, i, tools, ui::state(m.chrome.focus, uint8_t(ShelfModel::tag_card0 + i), k.enabled));
    }
    if (m.pair) {
        pair_titles(c, shelf::pair_titles);
        pair(c, shelf::pair, *m.pair, {}, ui::Edge::single, false);
    }
    for (uint8_t i = 0; !pick && i < m.shortcut_count && i < m.shortcuts.size(); ++i) {
        const ShelfModel::Shortcut &s = m.shortcuts[i];
        ui::tile(c, shelf::shortcut(i, m.shortcut_count), { .icon = s.icon, .tile = *s.tile, .title = s.title, .subtitle = s.subtitle },
            ui::state(m.chrome.focus, uint8_t(ShelfModel::tag_shortcut0 + i), s.enabled));
    }
}

} // namespace od3d
