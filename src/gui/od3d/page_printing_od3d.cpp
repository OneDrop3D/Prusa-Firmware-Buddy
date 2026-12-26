/// @file
#include "page_printing_od3d.hpp"
#include "page_stylo_od3d.hpp" // stylo_page::picto

#include <algorithm>
#include <img_resources.hpp>

namespace od3d {

namespace {
    /// Un bloc : l'icône dans sa tuile, puis le mot et sa valeur dessous, ou un mot seul (deux lignes s'il est long)
    void action(ui::Canvas &c, uint8_t tag, const img::Resource *icon, const ui::Text &label, const ui::Text &value, ui::State st, ui::Look look = ui::Look::card, bool pen = false) {
        const Rect16 r = printing_button(tag, pen);
        if (!c.touches(r)) {
            return;
        }
        if (!value.empty()) {
            ui::tile(c, r, { .icon = icon, .title = label, .subtitle = value, .look = look }, st);
            return;
        }
        ui::tile(c, r, { .icon = icon, .look = look }, st);
        const Rect16 text = ui::tile_text(r);
        const uint8_t lines = ui::width(c.frame().chars(label)) > text.Width() ? 2 : 1;
        ui::paragraph(c, layout::lines(text, lines), label, style::font_body, ui::skin(look, st, c.ground()).fg, lines);
    }

    /// Le bandeau au repos : l'information, sans boîte (rien à toucher). À droite, la suite quand c'est fini (« Retirez la pièce »),
    /// sinon « Préréglé », l'icône et la valeur de chaque consigne d'un préréglage prioritaire sur le fichier : sans le mot si la
    /// place manque, rien à côté d'un message plus long
    void info_line(ui::Canvas &c, const PrintingModel &m) {
        Rect16 line = layout::lines(layout::before(layout::after(printing_status(), style::pad, 0), style::pad, 0), 1);
        if (!c.touches(line)) {
            return;
        }
        const ui::Text info = ui::raw(m.status.text);
        if (m.last_line[0] && !m.pen) {
            const ui::Text next = ui::raw(m.last_line.data());
            ui::label(c, line, next, style::font_body, style::text_strong, Align_t::RightCenter());
            ui::label(c, layout::before(line, ui::width(c.frame().chars(next)), style::pad), info, style::font_body, style::text_soft);
            return;
        }
        static constexpr const img::Resource *icons[] = { &img::nozzle_16x16, &img::heatbed_16x16, &img::enclosure_16x16 };
        constexpr int16_t beside = style::ring; // une icône et sa valeur, serrées comme dans l'en-tête
        int16_t values = 0;
        for (const auto &v : m.preset) {
            values += v[0] ? int16_t(style::icon + beside + ui::width(c.frame().chars(ui::raw(v.data()))) + style::pad_min) : 0;
        }
        if (values) {
            const ui::Text word = ui::tr(N_("Preset:"));
            const int16_t word_w = int16_t(ui::width(c.frame().chars(word)) + style::pad_min);
            const int16_t room = int16_t(line.Width() - ui::width(c.frame().chars(info)) - style::pad + style::pad_min);
            Rect16 at = layout::right(line, int16_t(values + (room >= values + word_w ? word_w : 0) - style::pad_min));
            if (at.Width() > values) {
                ui::label(c, at, word, style::font_body, style::text_muted);
                at = layout::after(at, word_w, 0);
            }
            for (uint8_t i = 0; i < m.preset.size() && room >= values; ++i) {
                if (m.preset[i][0]) {
                    const ui::Text v = ui::raw(m.preset[i].data());
                    c.icon(at.TopLeft(), *icons[i]);
                    at = layout::after(at, style::icon, beside);
                    ui::label(c, at, v, style::font_body, style::text_strong);
                    at = layout::after(at, ui::width(c.frame().chars(v)), style::pad_min);
                }
            }
        }
        ui::label(c, line, info, style::font_body, style::text_soft);
    }

    /// Le grand nombre : les chiffres en font_hero, « h », « min », « ~ » plus petits, posés sur la même ligne. Rend la place à
    /// sa droite, pour un texte posé sur cette ligne aussi
    Rect16 big_number(ui::Canvas &c, Rect16 line, const PrintingModel &m) {
        const int16_t base = int16_t(line.Top() + style::ink_bottom(style::font_hero)); // la ligne de base
        const int16_t letters = int16_t(base - style::ink_bottom(style::font_value));
        int16_t x = line.Left();
        for (uint8_t i = 0; i < m.hero.size(); ++i) {
            const ui::Text t = ui::raw(m.hero[i].data());
            if (!m.hero[i][0]) {
                continue;
            }
            const style::FontRole font = i % 2 ? style::font_hero : style::font_value;
            const Rect16 r(x, i % 2 ? int16_t(line.Top()) : letters, ui::width(c.frame().chars(t), font), style::line_h(font));
            c.text(r, t, font, style::text_strong);
            x = int16_t(x + r.Width() + style::ring);
        }
        const int16_t top = int16_t(base - style::ink_bottom(style::font_body));
        return Rect16::fromLTRB(int16_t(x + style::gap_s), top, int16_t(line.Left() + line.Width()), int16_t(top + style::line_h(style::font_body)));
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
        c.icon(layout::centered(well, style::icon, style::icon).TopLeft(), img::print_16x16, ui::IconLook::dimmed);
    }

    // La colonne : « Reste » et la bobine en cours, le temps en grand et la hauteur, l'heure de fin et « 47 % »
    ui::body(c, printing_column(), ui::skin(ui::Look::card, {}, c.ground()));
    const Rect16 head = printing_head(), at = printing_spool();
    ui::label(c, head, m.head, style::font_body, style::text_muted);
    const bool disc = m.pen ? m.pen_colour.has_value() : m.has_spool;
    if (disc && m.pen) { // la pastille du stylo à la place de la bobine
        c.round(at, style::pill(at.Height()), *m.pen_colour);
        c.border(at, style::pill(at.Height()), style::text_muted, style::line_w); // un stylo noir se voit sur la carte
    } else if (disc) {
        c.spool(at.TopLeft(), m.spool, at.Width());
    }
    if (m.pen || disc) {
        const Rect16 name = layout::after(disc ? layout::before(head, at.Width()) : head, ui::width(c.frame().chars(m.head)));
        ui::label(c, name, ui::raw(m.pen ? m.last_line.data() : m.spool_label.data()), style::font_body, style::text_soft, Align_t::RightCenter());
    }
    const Rect16 height = big_number(c, printing_hero(), m);
    ui::label(c, height, ui::raw(m.height.data()), style::font_body, style::text_soft, Align_t::RightCenter());

    const Rect16 state_line = printing_state();
    const int16_t share_w = ui::width(c.frame().chars(ui::raw(m.share.data())), style::font_value);
    ui::label(c, state_line, ui::raw(m.share.data()), style::font_value, style::text_strong, Align_t::RightCenter());
    const Rect16 end = layout::before(state_line, share_w, style::gap);
    const ui::Text state_text = ui::raw(m.state.data());
    const bool wide = ui::width(c.frame().chars(state_text), style::font_value) > end.Width();
    ui::label(c, end, state_text, wide ? style::font_body : style::font_value, style::text_strong);

    // La frise : la piste, faite en accent, curseur blanc
    const Rect16 strip = printing_strip();
    ui::bar(c, strip, m.percent);
    // DESIGN-20 : à 0 %, pas à x − 1 (hors de la frise, la colonne restait blanche)
    const int16_t cursor = int16_t(std::clamp<int>(strip.Left() + strip.Width() * m.percent / 100 - 1, strip.Left(), strip.Left() + strip.Width() - style::marker_h));
    c.fill(Rect16(cursor, strip.Top(), style::marker_h, strip.Height()), style::text_strong);

    if (m.status.kind == ui::Status::Kind::info) {
        info_line(c, m);
    } else {
        ui::status_band(c, printing_status(), m.status, ui::state(m.chrome.focus, Tag::tag_status));
    }

    // Les blocs
    const auto state = [&m](uint8_t tag, bool on) { return ui::state(m.chrome.focus, tag, on); };
    action(c, Tag::tag_speed, &img::speed_16x16, ui::tr(N_("Speed")), ui::raw(m.speed.data()), state(Tag::tag_speed, m.speed_on));
    if (m.pen) { // « Appui » (sa feuille : − et +) à la place de Paramètres et de Live Z
        action(c, Tag::tag_adjust, &img::height_16x16, ui::tr(N_("Pen depth")), ui::raw(m.pressure.data()), state(Tag::tag_adjust, m.adjust_on), ui::Look::card, m.pen);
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
