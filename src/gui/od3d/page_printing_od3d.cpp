/// @file
#include "page_printing_od3d.hpp"
#include "page_stylo_od3d.hpp" // stylo_page::picto

#include <algorithm>
#include <img_resources.hpp>

namespace od3d {

namespace {
    /// Un bloc : l'icône dans sa tuile, puis le mot et sa valeur dessous, ou un mot seul (deux lignes s'il est long)
    void action(ui::Canvas &c, uint8_t tag, const img::Resource *icon, const ui::Text &label, const ui::Text &value, ui::State st, ui::Look look = ui::Look::card) {
        const Rect16 r = printing_button(tag);
        if (!c.touches(r)) {
            return;
        }
        if (!value.empty()) {
            ui::tile(c, r, { .icon = icon, .title = label, .subtitle = value, .look = look }, st);
            return;
        }
        ui::tile(c, r, { .icon = icon, .look = look }, st);
        const Rect16 right = layout::after(r, style::pad_s + style::icon_tile, style::gap_s);
        const int16_t w = right.Width() - style::ring, lh = style::line_h(style::font_body);
        const bool two = ui::glyphs(c.frame().chars(label)) * style::char_w(style::font_body) > w;
        ui::paragraph(c, Rect16(right.Left(), layout::centered(r, w, two ? 2 * lh : lh).Top(), w, 2 * lh), label, style::font_body, ui::skin(look, st, c.ground()).fg, 2);
    }

    /// « Préréglé », puis l'icône et la valeur de chaque consigne d'un préréglage prioritaire sur le fichier ; rien sinon.
    /// Le libellé traduit : 8 caractères au plus, sinon la 3e valeur ne tient plus (plateau à 100°)
    void preset_line(ui::Canvas &c, Rect16 line, const PrintingModel &m) {
        static constexpr const img::Resource *icons[] = { &img::nozzle_16x16, &img::heatbed_16x16, &img::enclosure_16x16 };
        const auto write = [&](const ui::Text &t, Color fg) {
            ui::label(c, line, t, style::font_body, fg);
            line = layout::after(line, int16_t(ui::glyphs(c.frame().chars(t)) * style::char_w(style::font_body)), style::gap_s);
        };
        bool named = false;
        for (uint8_t i = 0; i < m.preset.size() && c.touches(line); ++i) {
            if (!m.preset[i][0]) {
                continue;
            }
            if (!named) {
                write(ui::tr(N_("Preset:")), style::text_muted);
                named = true;
            }
            c.icon({ line.Left(), line.Top() }, *icons[i]);
            line = layout::after(line, style::icon, style::gap_s / 2);
            write(ui::raw(m.preset[i].data()), style::text_strong);
        }
    }
    /// Le grand nombre : les chiffres en font_hero, « h », « min », « ~ » plus petits, posés sur la même ligne. Rend la place à
    /// sa droite, à la hauteur de ces lettres
    Rect16 big_number(ui::Canvas &c, Rect16 line, const PrintingModel &m) {
        const int16_t letters = int16_t(line.Top() + line.Height() - style::gap_chrome - style::line_h(style::font_value)); // les deux lignes de base se suivent
        int16_t x = line.Left();
        for (uint8_t i = 0; i < m.hero.size(); ++i) {
            const ui::Text t = ui::raw(m.hero[i].data());
            if (!m.hero[i][0]) {
                continue;
            }
            const style::FontRole font = i % 2 ? style::font_hero : style::font_value;
            const Rect16 r(x, i % 2 ? int16_t(line.Top()) : letters, int16_t(ui::glyphs(c.frame().chars(t)) * style::char_w(font)), style::line_h(font));
            c.text(r, t, font, style::text_strong);
            x = int16_t(x + r.Width() + style::ring);
        }
        return Rect16::fromLTRB(x, letters, int16_t(line.Left() + line.Width()), int16_t(letters + style::line_h(style::font_value)));
    }
} // namespace

void draw_printing(ui::Canvas &c, const PrintingModel &m) {
    using Tag = PrintingModel::Tag;
    c.background(ui::Ground::page);

    // Le puits de l'image ; sans image, l'icône de l'impression au milieu
    const Rect16 well = printing_well();
    ui::body(c, well, ui::skin(ui::Look::well, {}, c.ground()));
    if (!m.image && m.pen) {
        stylo_page::picto(c, layout::inset(well, style::pad), m.pen_colour); // un fichier stylo sans vignette : un stylo
    } else if (!m.image && c.touches(well)) {
        c.icon(point_i16_t { int16_t(well.Left() + (well.Width() - style::icon) / 2), int16_t(well.Top() + (well.Height() - style::icon) / 2) }, img::print_16x16, ui::IconLook::dimmed);
    }

    // La colonne : « Reste » et la bobine en cours, le temps en grand et la hauteur, l'heure de fin et « 47 % »
    const Rect16 col = printing_column();
    ui::body(c, col, ui::skin(ui::Look::card, {}, c.ground()));
    const Rect16 head = printing_head(), at = printing_spool();
    ui::label(c, head, m.head, style::font_body, style::text_muted);
    if (m.pen) { // la pastille du stylo à la place de la bobine
        if (m.pen_colour && c.touches(at)) {
            c.round(at, style::pill(at.Height()), *m.pen_colour);
            c.border(at, style::pill(at.Height()), style::text_muted, style::line_w); // un stylo noir se voit sur la carte
        }
    } else if (m.has_spool) {
        c.spool({ at.Left(), at.Top() }, m.spool, at.Width());
        ui::label(c, layout::after(head, int16_t(ui::glyphs(c.frame().chars(m.head)) * style::char_w(style::font_body)), style::gap), ui::raw(m.spool_label.data()), style::font_body, style::text_soft, Align_t::RightCenter());
    }
    const Rect16 height = big_number(c, printing_hero(), m);
    ui::label(c, height, ui::raw(m.height.data()), style::font_body, style::text_soft, Align_t::RightCenter());

    const bool last = m.last_line[0] || m.preset[0][0] || m.preset[1][0] || m.preset[2][0];
    const Rect16 state_line = printing_state(last);
    const int16_t share_w = int16_t(ui::glyphs(c.frame().chars(ui::raw(m.share.data()))) * style::char_w(style::font_value));
    ui::label(c, state_line, ui::raw(m.share.data()), style::font_value, style::text_strong, Align_t::RightCenter());
    const Rect16 end = layout::before(state_line, share_w, style::gap);
    const ui::Text state_text = ui::raw(m.state.data());
    const bool wide = ui::glyphs(c.frame().chars(state_text)) * style::char_w(style::font_value) > end.Width();
    ui::label(c, end, state_text, wide ? style::font_body : style::font_value, style::text_strong);

    if (m.last_line[0]) {
        ui::label(c, printing_last_line(), ui::raw(m.last_line.data()), style::font_body, style::text_soft);
    } else {
        preset_line(c, printing_last_line(), m);
    }

    // La frise : piste de h_track, faite en accent, curseur blanc
    const Rect16 strip = printing_strip();
    ui::bar(c, layout::centered(strip, strip.Width(), style::h_track), m.percent);
    // DESIGN-20 : à 0 %, pas à x − 1 (hors de la frise, la colonne restait blanche)
    const int16_t cursor = int16_t(std::clamp<int>(strip.Left() + strip.Width() * m.percent / 100 - 1, strip.Left(), strip.Left() + strip.Width() - style::marker_h));
    c.fill(Rect16(cursor, strip.Top(), style::marker_h, strip.Height()), style::text_strong);

    ui::status_band(c, printing_status(), m.status, ui::state(m.chrome.focus, Tag::tag_status));

    // Les blocs
    const auto state = [&m](uint8_t tag, bool on) { return ui::state(m.chrome.focus, tag, on); };
    action(c, Tag::tag_speed, &img::speed_16x16, ui::tr(N_("Speed")), ui::raw(m.speed.data()), state(Tag::tag_speed, m.speed_on));
    if (m.pen) { // « Appui » (sa feuille : − et +) à la place de Paramètres ; rien à la place de Live Z
        action(c, Tag::tag_adjust, &img::height_16x16, ui::tr(N_("Pen depth")), ui::raw(m.pressure.data()), state(Tag::tag_adjust, m.adjust_on));
    } else {
        action(c, Tag::tag_adjust, m.adjust_icon, m.adjust, {}, state(Tag::tag_adjust, m.adjust_on));
        action(c, Tag::tag_live_z, &img::height_16x16, ui::tr(N_("Live Z")), ui::raw(m.live_z.data()), state(Tag::tag_live_z, m.live_z_on));
    }
    // UI-53 : « Pause » garde le focus pendant la mise en pause et la reprise (grisée, sans effet) : il se voit
    action(c, Tag::tag_pause, m.pause_icon, m.pause, {}, { .focused = m.chrome.focus == Tag::tag_pause, .disabled = !m.pause_on }, m.resume ? ui::Look::primary : ui::Look::card);
    action(c, Tag::tag_sleep, &img::moon_16x16, m.sleep, {}, state(Tag::tag_sleep, true));
    action(c, Tag::tag_stop, m.stop_icon, m.stop, {}, { .focused = m.chrome.focus == Tag::tag_stop, .disabled = !m.stop_on }, m.stop_danger ? ui::Look::danger : ui::Look::card); // NAV-1 : comme « Pause »
}

} // namespace od3d
