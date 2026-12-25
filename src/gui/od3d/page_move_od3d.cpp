/// @file
#include "page_move_od3d.hpp"

#include <iterator>

namespace od3d {

namespace move {

    // style-debut: chevrons tracés au trait (inventaire §1.3 : 13 × 8 px, trait de 2 px ; d'angle : 9 px), centrés sur at
    constexpr int16_t chevron_w = 13, chevron_h = 8; ///< l'encre d'un chevron vers le haut ou le bas ; vers un côté, l'inverse
    void chevron(ui::Canvas &c, point_i16_t at, Arrow a, Color color) {
        if (a >= Arrow::up_left) {
            const int sx = (a == Arrow::up_left || a == Arrow::down_left) ? -1 : 1;
            const int sy = (a == Arrow::up_left || a == Arrow::up_right) ? -1 : 1;
            const int tx = at.x + 4 * sx, ty = at.y + 4 * sy; // la pointe, vers le coin
            c.fill(Rect16(int16_t(std::min(tx, tx - sx)), int16_t(std::min(ty, ty - 8 * sy)), 2, 9), color);
            c.fill(Rect16(int16_t(std::min(tx, tx - 8 * sx)), int16_t(std::min(ty, ty - sy)), 9, 2), color);
            return;
        }
        const bool vertical = a == Arrow::up || a == Arrow::down;
        const int s = (a == Arrow::down || a == Arrow::right) ? 1 : -1; // côté de la pointe
        for (int k = 0; k <= 6; ++k) {
            for (int side = -1; side <= 1; side += 2) {
                if (vertical) {
                    c.fill(Rect16(int16_t(at.x + side * (6 - k)), int16_t(at.y - 3 * s + k * s), 1, 2), color);
                } else {
                    c.fill(Rect16(int16_t(at.x - 3 * s + k * s), int16_t(at.y + side * (6 - k)), 2, 1), color);
                }
            }
        }
    }
    // style-fin

    void arrow_key(ui::Canvas &c, Rect16 r, Arrow a, const ui::Text &label, bool label_above, ui::State st, bool accent) {
        if (!c.touches(r)) {
            return;
        }
        ui::button(c, r, {}, st);
        const ui::Skin s = ui::skin(ui::Look::raised, st, c.ground());
        const Color arrow_color = st.disabled ? style::text_faint : accent ? style::accent
                                                                           : s.fg;
        const int16_t cx = int16_t(r.Left() + r.Width() / 2);
        if (label.empty()) {
            chevron(c, { cx, int16_t(r.Top() + r.Height() / 2) }, a, arrow_color);
            return;
        }
        // Au milieu ensemble, d'après ce qu'on voit : l'encre du chevron, pad_s, celle du libellé
        const int16_t arrow_h = a == Arrow::up || a == Arrow::down ? chevron_h : chevron_w, label_h = style::ink_bottom(style::font_body) - style::ink_top(style::font_body);
        const int16_t top = int16_t(r.Top() + (r.Height() - arrow_h - style::pad_s - label_h) / 2);
        const int16_t arrow_top = label_above ? int16_t(top + label_h + style::pad_s) : top;
        const int16_t label_top = label_above ? top : int16_t(top + arrow_h + style::pad_s);
        chevron(c, { cx, int16_t(arrow_top + (arrow_h - 1) / 2) }, a, arrow_color);
        ui::label(c, Rect16(r.Left(), int16_t(label_top - style::ink_top(style::font_body)), r.Width(), style::line_h(style::font_body)), label, style::font_body, s.fg, Align_t::Center());
    }

    void bed_key(ui::Canvas &c, Rect16 r, bool up, ui::State st) {
        if (!c.touches(r)) {
            return;
        }
        arrow_key(c, r, up ? Arrow::up : Arrow::down, {}, false, st);
        const ui::Skin s = ui::skin(ui::Look::raised, st, c.ground());
        const int16_t cx = int16_t(r.Left() + r.Width() / 2), cy = int16_t(r.Top() + r.Height() / 2);
        const int16_t w = int16_t(2 * style::icon);
        const int16_t y = up ? int16_t(cy + style::icon / 2 + style::gap_s) : int16_t(cy - style::icon / 2 - style::gap_s - style::border_w);
        c.fill(Rect16(int16_t(cx - w / 2), y, uint16_t(w), style::border_w), st.disabled ? style::text_faint : s.fg);
    }

} // namespace move

namespace {

    using M = MoveModel;
    using move::Arrow;

    struct Key {
        Arrow arrow;
        const char *label; ///< msgid (translated) ou texte tel quel
        bool translated;
        bool label_above; ///< Y-, Z- : le libellé au-dessus du chevron
    };
    constexpr Key keys[] = {
        { Arrow::left, "X-", false, false },
        { Arrow::right, "X+", false, false },
        { Arrow::up, "Y+", false, false },
        { Arrow::down, "Y-", false, true },
        { Arrow::none, nullptr, false, false },
        { Arrow::up_left, nullptr, false, false },
        { Arrow::up_right, nullptr, false, false },
        { Arrow::down_left, nullptr, false, false },
        { Arrow::down_right, nullptr, false, false },
        { Arrow::up, nullptr, false, false }, // le plateau monte (bed_key)
        { Arrow::down, nullptr, false, false }, // le plateau descend
        { Arrow::down, N_("Extrude"), true, false },
        { Arrow::up, N_("Retract"), true, false },
    };
    static_assert(std::size(keys) == M::tag_step0);

    /// Touche de la croix ou des colonnes : le chevron et son libellé centrés ensemble, ou le chevron d'angle seul, ou
    /// l'icône de l'origine. dimmed : grisée mais ciblable (E avec la buse froide : elle dit pourquoi elle refuse)
    void key(ui::Canvas &c, uint8_t tag, ui::State st) {
        const Rect16 r = move::key(tag);
        const Key &k = keys[tag];
        if (k.arrow == Arrow::none) {
            if (c.touches(r)) {
                // « XY » : la maison seule est aussi celle de l'onglet Accueil
                ui::tile(c, r, { .icon = &img::home_full_16x16, .title = ui::raw("XY"), .stacked = true, .look = ui::Look::raised }, st);
            }
            return;
        }
        if (tag == M::tag_z_plus || tag == M::tag_z_minus) { // essai du 11/12 : l'effet sur le plateau, plus « Z+ / Z− »
            move::bed_key(c, r, tag == M::tag_z_plus, st);
            return;
        }
        const ui::Text label = !k.label ? ui::Text {} : k.translated ? ui::tr(k.label)
                                                                     : ui::raw(k.label);
        move::arrow_key(c, r, k.arrow, label, k.label_above, st, tag == M::tag_extrude);
    }

    /// Le plan du plateau : puits, grille tous les 50 mm en X et 55 mm en Y, réticule, légende si elle tient, point. Sans
    /// origine : pas de grille, la phrase qui dit quoi faire
    void bed_map(ui::Canvas &c, const MoveModel &m) {
        const Rect16 r = move::map;
        if (!c.touches(r)) {
            return;
        }
        ui::body(c, r, ui::skin(ui::Look::well, {}, c.ground()));
        const Rect16 inner = layout::before(layout::after(r, style::pad, 0), style::pad, 0);
        if (!m.head_known) {
            const ui::Text say = m.busy ? ui::tr(N_("Homing, please wait...")) : ui::tr(N_("Position unknown: touch here to home"));
            const std::span<const char> text = c.frame().chars(say);
            const uint8_t lines = uint8_t(std::min<int>(ui::line_count({ text.data(), text.size() }, inner.Width()), inner.Height() / style::line_h(style::font_body)));
            ui::paragraph(c, layout::lines(inner, lines), say, style::font_body, style::text_soft, lines, Align_t::Center());
            return;
        }
        constexpr int16_t grid_x_mm = 50, grid_y_mm = 55;
        for (int16_t mm = grid_x_mm; mm < m.bed_x_mm; mm += grid_x_mm) {
            c.fill(Rect16(move::pixel_x(mm, m.bed_x_mm), r.Top(), style::line_w, r.Height()), style::grid);
        }
        for (int16_t mm = grid_y_mm; mm < m.bed_y_mm; mm += grid_y_mm) {
            c.fill(Rect16(r.Left(), move::pixel_y(mm, m.bed_y_mm), r.Width(), style::line_w), style::grid);
        }
        c.fill(move::crosshair_column(m.head), style::crosshair);
        c.fill(move::crosshair_row(m.head), style::crosshair);
        // La légende en bas à gauche, entière ou pas du tout (plutôt que coupée au milieu d'un mot) ; aucun trait ne la barre
        const ui::Text hint = ui::tr(N_("where to?"));
        const int16_t hint_w = ui::width(c.frame().chars(hint));
        if (const Rect16 hint_line = layout::above(layout::bottom(inner, style::line_h(style::font_body) + style::gap_s), style::gap_s, 0); hint_w <= hint_line.Width()) {
            const Rect16 hint_rect = layout::left(hint_line, hint_w);
            c.fill(hint_rect, style::thumb_back);
            ui::label(c, hint_rect, hint, style::font_body, style::text_muted);
        }
        const Rect16 dot = move::dot(m.head);
        c.round(dot, style::pill(dot.Height()), style::text_strong);
        const Rect16 core = layout::inset(dot, style::ring);
        c.round(core, style::pill(core.Height()), style::accent);
    }

} // namespace

void draw_move(ui::Canvas &c, const MoveModel &m) {
    c.background(ui::Ground::page);
    ui::body(c, move::cross, ui::skin(ui::Look::card, {}, c.ground()));
    for (uint8_t tag = 0; tag < M::tag_step0; ++tag) {
        const bool dimmed = m.cold && (tag == M::tag_extrude || tag == M::tag_retract);
        key(c, tag, { .focused = m.chrome.focus == tag, .disabled = dimmed });
    }
    ui::label(c, move::value_line(0), ui::raw(m.z_text.data()), style::font_body, style::text_muted, Align_t::Center());
    ui::label(c, move::value_line(1), ui::raw(m.e_text.data()), style::font_body, m.cold ? style::tone_text(style::Tone::warning) : style::text_muted, Align_t::Center());
    bed_map(c, m);
    ui::label(c, move::position, ui::raw(m.position.data()), style::font_body, style::text_soft);
    ui::button(c, move::motors, { .label = ui::tr(N_("Turn motors off")) }, ui::state(m.chrome.focus, M::tag_motors));

    static constexpr const char *step_labels[] = { "0.1 mm", "1 mm", "10 mm", "50 mm" };
    ui::label(c, move::step_title, ui::tr(N_("Step")), style::font_body, style::text_muted);
    for (uint8_t i = 0; i < std::size(step_labels); ++i) {
        ui::button(c, move::step(i), { .label = ui::raw(step_labels[i]), .look = i == m.step ? ui::Look::selected : ui::Look::card }, ui::state(m.chrome.focus, uint8_t(M::tag_step0 + i)));
    }
}

} // namespace od3d
