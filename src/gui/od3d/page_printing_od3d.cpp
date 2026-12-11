/// @file
#include "page_printing_od3d.hpp"
#include "page_status_od3d.hpp"

#include <algorithm>
#include <img_resources.hpp>

namespace od3d {

namespace {
    Rect16 next_line(Rect16 prev, style::FontRole f) {
        return Rect16(prev.Left(), int16_t(prev.Top() + prev.Height()), prev.Width(), style::line_h(f));
    }

    // style-debut: en attente du socle (ui::button coupe un libellé de deux lignes à 7 caractères dans une colonne de 86 px :
    // « Repr... », « Impr... à no... » ; l'ancien pied en tenait 9 par ligne)
    /// Un bouton du pied en texte seul : une ligne, ou deux coupées aux espaces, à ring px des bords
    void narrow_button(ui::Canvas &c, Rect16 r, const ui::Text &t, ui::Look look, ui::State st) {
        if (!c.touches(r)) {
            return;
        }
        const ui::Skin skin = ui::skin(look, st, c.ground());
        ui::body(c, r, skin);
        const Rect16 inner = layout::inset(r, style::ring);
        const int lh = style::line_h(style::font_body);
        if (ui::glyphs(c.frame().chars(t)) * style::char_w(style::font_body) <= inner.Width()) {
            ui::label(c, inner, t, style::font_body, skin.fg, Align_t::Center());
            return;
        }
        paragraph(c, layout::centered(inner, inner.Width(), int16_t(2 * lh)), t, style::font_body, skin.fg, 2, Align_t::Center());
    }
    // style-fin
} // namespace

void draw_printing(ui::Canvas &c, const PrintingModel &m) {
    using Tag = PrintingModel::Tag;
    c.background(ui::Ground::page);

    // Le puits de l'image ; sans image, l'icône de l'impression au milieu
    const Rect16 well = printing_well();
    ui::body(c, well, ui::skin(ui::Look::well, {}, c.ground()));
    if (!m.image && c.touches(well)) {
        c.icon(point_i16_t { int16_t(well.Left() + (well.Width() - style::icon) / 2), int16_t(well.Top() + (well.Height() - style::icon) / 2) }, img::print_16x16, ui::IconLook::dimmed);
    }

    // La colonne : « 47 % », la bobine en cours et « 2 · PLA », le temps qui reste et la hauteur, l'heure de fin ou l'état
    const Rect16 col = printing_column();
    ui::body(c, col, ui::skin(ui::Look::card, {}, c.ground()));
    const Rect16 hero = printing_hero();
    c.text(hero, ui::raw(m.hero.data()), style::font_hero, style::text_strong);
    const Rect16 remaining = next_line(hero, style::font_body);
    ui::label(c, remaining, ui::raw(m.remaining.data()), style::font_body, style::text_soft);
    ui::label(c, next_line(remaining, style::font_body), ui::raw(m.state.data()), style::font_body, style::text_muted);
    if (m.has_spool) {
        const point_i16_t at { int16_t(col.Left() + col.Width() - style::pad - style::spool_l), int16_t(col.Top() + style::pad_s) };
        c.spool(at, m.spool, style::spool_l);
        ui::label(c, Rect16(col.Left(), int16_t(at.y + style::spool_l + style::gap_s), uint16_t(col.Width() - style::pad), style::line_h(style::font_body)),
            ui::raw(m.spool_label.data()), style::font_body, style::text_soft, Align_t::RightCenter());
    }

    // La frise : piste de h_track, faite en accent, curseur blanc
    const Rect16 strip = printing_strip();
    ui::bar(c, layout::centered(strip, strip.Width(), style::h_track), m.percent);
    const int16_t cursor = int16_t(std::min<int>(strip.Left() + strip.Width() * m.percent / 100 - 1, strip.Left() + strip.Width() - style::marker_h));
    c.fill(Rect16(cursor, strip.Top(), style::marker_h, strip.Height()), style::text_strong);

    ui::status_band(c, printing_status(), m.status, ui::state(m.chrome.focus, Tag::tag_status), ui::state(m.chrome.focus, Tag::tag_cancel));

    // Le pied : 40 px, texte seul (décision du 11/12)
    ui::value(c, printing_button(0), { .label = ui::tr(N_("Speed")), .value = ui::raw(m.speed.data()) }, ui::state(m.chrome.focus, Tag::tag_speed, m.speed_on));
    ui::value(c, printing_button(1), { .label = ui::tr(N_("Live Z")), .value = ui::raw(m.live_z.data()) }, ui::state(m.chrome.focus, Tag::tag_live_z, m.live_z_on));
    narrow_button(c, printing_button(2), m.adjust, ui::Look::card, ui::state(m.chrome.focus, Tag::tag_adjust, m.adjust_on));
    narrow_button(c, printing_button(3), m.pause, ui::Look::card, ui::state(m.chrome.focus, Tag::tag_pause, m.pause_on));
    narrow_button(c, printing_button(4), m.stop, m.stop_danger ? ui::Look::danger : ui::Look::card, ui::state(m.chrome.focus, Tag::tag_stop, m.stop_on));
}

} // namespace od3d
