/// @file
#include "page_spool_od3d.hpp"

#include <algorithm>
#include <iterator>

namespace od3d {

namespace {

    /// La 2e ligne d'un texte coupé par l'écran (après le premier '\n'), vide sans elle
    const char *second_line(const char *s) {
        while (*s && *s != '\n') {
            ++s;
        }
        return *s ? s + 1 : s;
    }

    /// Étapes 1 et 2 : la bobine, trois flèches vers le MMU (1) ou depuis lui (2), la case « MMU n »
    void picture(ui::Canvas &c, const ChangeSpoolModel &m) {
        const Rect16 r = change_spool::picture;
        if (!c.touches(r)) {
            return;
        }
        ui::body(c, r, ui::skin(ui::Look::card, {}, c.ground()));
        const Rect16 group = layout::centered(r, 4 * style::spool_xxl, style::spool_xxl);
        const Rect16 spool = layout::column(group, 3, 0);
        c.spool(point_i16_t { int16_t(spool.Left() + (spool.Width() - style::spool_xxl) / 2), spool.Top() }, m.picture, style::spool_xxl);

        const img::Resource &arrow = m.step == 1 ? img::arrow_left_10x16 : img::arrow_right_10x16;
        const Rect16 arrows = layout::centered(layout::column(group, 3, 1), 3 * arrow.w + 2 * style::gap_s, arrow.h);
        for (uint8_t i = 0; i < 3; ++i) {
            c.icon(point_i16_t { int16_t(arrows.Left() + i * (arrow.w + style::gap_s)), arrows.Top() }, arrow, style::accent);
        }

        static constexpr const char *numbers[] = { "1", "2", "3", "4", "5", "6", "7", "8" };
        const int16_t lh = style::line_h(style::font_body), vh = style::line_h(style::font_value);
        const Rect16 box = layout::centered(layout::column(group, 3, 2), layout::column(group, 3, 2).Width(), lh + vh + 2 * style::gap_s);
        c.border(box, style::radius_small, style::handle, style::border_w);
        ui::label(c, layout::top(layout::inset(box, style::gap_s), lh), ui::raw("MMU"), style::font_body, style::text_muted, Align_t::Center());
        ui::label(c, layout::bottom(layout::inset(box, style::gap_s), vh), ui::raw(numbers[m.slot % std::size(numbers)]), style::font_value, style::text, Align_t::Center());
    }

} // namespace

void draw_change_spool(ui::Canvas &c, const ChangeSpoolModel &m) {
    using M = ChangeSpoolModel;
    c.background(ui::Ground::page);
    ui::step_band(c, change_spool::band, m.steps);
    const auto st = [&](uint8_t tag, bool enabled = true) { return ui::state(m.chrome.focus, tag, enabled); };

    if (m.step < 3) {
        picture(c, m);
        const Rect16 title = change_spool::title, text = change_spool::text;
        ui::label(c, Rect16(int16_t(title.Left() + style::pad), title.Top(), uint16_t(title.Width() - 2 * style::pad), title.Height()), ui::raw(m.title.data()), style::font_title, style::text_strong);
        const int16_t lh = style::line_h(style::font_body);
        const Rect16 line(int16_t(text.Left() + style::pad), text.Top(), uint16_t(text.Width() - 2 * style::pad), lh);
        ui::label(c, line, ui::raw(m.text.data()), style::font_body, style::text);
        ui::label(c, Rect16(line.Left(), int16_t(line.Top() + lh), line.Width(), lh), ui::raw(second_line(m.text.data())), style::font_body, style::text);
    } else {
        for (uint8_t i = 0; i < M::materials; ++i) {
            const uint8_t tag = M::tag_material0 + i;
            ui::button(c, change_spool::target(tag), { .label = m.material[i], .look = i == m.material_chosen ? ui::Look::selected : ui::Look::card }, st(tag));
        }
        for (uint8_t i = 0; i < M::paints; ++i) {
            // Le bouton rond porte l'état (choisie : contour accent) ; la bobine de la couleur, grande, dedans
            const uint8_t tag = M::tag_paint0 + i;
            ui::button(c, change_spool::target(tag), { .spool = &m.paint[i], .spool_d = style::spool_l, .look = i == m.paint_chosen ? ui::Look::selected : ui::Look::card, .disc = true }, st(tag));
        }
        // Le nom sous la couleur choisie, dans la largeur de deux colonnes (« orange » dépasse la sienne)
        Rect16 name = change_spool::paint_line;
        if (m.paint_chosen >= 0) {
            const Rect16 disc = change_spool::target(uint8_t(M::tag_paint0 + m.paint_chosen));
            const int16_t w = 2 * disc.Width();
            const int16_t x = int16_t(disc.Left() + (disc.Width() - w) / 2);
            name = Rect16(std::clamp<int16_t>(x, name.Left(), int16_t(name.Left() + name.Width() - w)), name.Top(), w, name.Height());
        }
        ui::label(c, name, m.paint_name, style::font_body, m.paint_chosen >= 0 ? style::text_strong : style::text_soft, Align_t::Center());
        for (uint8_t i = 0; i < M::weights; ++i) {
            const uint8_t tag = M::tag_weight0 + i;
            ui::button(c, change_spool::target(tag), { .label = m.weight[i], .look = i == m.weight_chosen ? ui::Look::selected : ui::Look::card }, st(tag));
        }
    }

    if (m.partial) {
        ui::button(c, change_spool::target(M::tag_partial), { .label = ui::tr(N_("Started spool")) }, st(M::tag_partial, m.primary_enabled));
    }
    ui::button(c, change_spool::target(M::tag_cancel, m.partial), { .label = ui::tr(N_("Cancel")), .look = ui::Look::outline }, st(M::tag_cancel));
    // Le MMU attend le filament : une phrase dans un puits, pas un bouton éteint
    ui::button(c, change_spool::target(M::tag_primary, m.partial), { .label = m.primary, .spool = m.step == 3 ? &m.done : nullptr, .look = m.waiting ? ui::Look::well : ui::Look::primary }, st(M::tag_primary, m.primary_enabled || m.waiting));
}

void draw_spool_usage(ui::Canvas &c, const SpoolUsageModel &m) {
    using M = SpoolUsageModel;
    namespace u = spool_usage_page;
    c.background(ui::Ground::page);

    // La bobine, son reste en grand, la longueur et le remplissage, le nom, « Bientôt vide »
    if (c.touches(u::card)) {
        ui::body(c, u::card, ui::skin(ui::Look::card, {}, c.ground()));
        const Rect16 in = layout::inset(u::card, style::gap_s); // les textes : toute la largeur (« ~650 m · 100 % »)
        c.spool(point_i16_t { int16_t(in.Left() + (in.Width() - style::spool_hero) / 2), int16_t(u::card.Top() + style::pad) }, m.look, style::spool_hero);
        const int16_t lh = style::line_h(style::font_body), vh = style::line_h(style::font_value);
        Rect16 line(in.Left(), int16_t(u::card.Top() + style::pad + style::spool_hero + style::gap), in.Width(), vh);
        ui::label(c, line, ui::raw(m.weight.data()), style::font_value, m.low ? style::tone_text(style::Tone::warning) : style::text_strong, Align_t::Center());
        line = Rect16(line.Left(), int16_t(line.Top() + vh), line.Width(), lh);
        ui::label(c, line, ui::raw(m.detail.data()), style::font_body, style::text_muted, Align_t::Center());
        line = Rect16(line.Left(), int16_t(line.Top() + lh + style::gap_s), line.Width(), lh);
        ui::label(c, line, ui::raw(m.name.data()), style::font_body, style::text_soft, Align_t::Center());
        if (m.low) {
            line = Rect16(line.Left(), int16_t(line.Top() + lh), line.Width(), lh);
            ui::label(c, line, ui::tr(N_("Running low")), style::font_body, style::tone_text(style::Tone::warning), Align_t::Center());
        }
    }

    // Trois lignes réglables : le chevron dit qu'un clic ouvre l'éditeur
    static constexpr const char *labels[] = { N_("Net weight (new)"), N_("Remaining"), N_("Low-spool alert") };
    const img::Resource *const icons[] = { &img::spool_16x16, &img::spool_16x16, &img::warning_16x16 };
    for (uint8_t i = 0; i < std::size(labels); ++i) {
        const ui::Edge edge = i == 0 ? ui::Edge::first : i + 1 == std::size(labels) ? ui::Edge::last
                                                                                      : ui::Edge::middle;
        ui::row(c, u::target(i), { .icon = icons[i], .tile = style::tile_filament, .label = ui::tr(labels[i]), .value = ui::raw(m.values[i].data()), .accessory = ui::Accessory::chevron },
            ui::state(m.chrome.focus, i, m.enabled[i]), edge);
    }
    // La note, trois lignes coupées par l'écran
    const int16_t lh = style::line_h(style::font_body);
    const char *text = m.note.data();
    for (uint8_t i = 0; i < 3 && *text; ++i, text = second_line(text)) {
        ui::label(c, Rect16(int16_t(u::note.Left() + style::pad), int16_t(u::note.Top() + i * lh), uint16_t(u::note.Width() - 2 * style::pad), lh), ui::raw(text), style::font_body, style::text_soft);
    }
    ui::button(c, u::full, { .label = ui::tr(N_("Full spool (100%)")), .look = ui::Look::outline }, ui::state(m.chrome.focus, M::tag_full, m.enabled[M::tag_full]));
}

} // namespace od3d
