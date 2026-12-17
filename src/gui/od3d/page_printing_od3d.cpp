/// @file
#include "page_printing_od3d.hpp"
#include "page_stylo_od3d.hpp" // stylo_page::picto

#include <algorithm>
#include <img_resources.hpp>

namespace od3d {

namespace {
    Rect16 next_line(Rect16 prev, style::FontRole f) {
        return Rect16(prev.Left(), int16_t(prev.Top() + prev.Height()), prev.Width(), style::line_h(f));
    }

    /// « Préréglé », puis l'icône et la valeur de chaque consigne d'un préréglage prioritaire sur le fichier ; rien sinon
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

    // La colonne : « 47 % », la bobine en cours et « 2 · PLA », le temps qui reste et la hauteur, l'heure de fin ou l'état
    const Rect16 col = printing_column();
    ui::body(c, col, ui::skin(ui::Look::card, {}, c.ground()));
    const Rect16 hero = printing_hero();
    c.text(hero, ui::raw(m.hero.data()), style::font_hero, style::text_strong);
    const Rect16 remaining = next_line(hero, style::font_body);
    ui::label(c, remaining, ui::raw(m.remaining.data()), style::font_body, style::text_soft);
    const Rect16 state = next_line(remaining, style::font_body);
    ui::label(c, state, ui::raw(m.state.data()), style::font_body, style::text_muted);
    if (!m.pen) {
        preset_line(c, next_line(state, style::font_body), m);
    }
    if (m.pen) { // la pastille du stylo à la place de la bobine, « Stylo 1 sur 2 : Noir » sous l'état
        ui::label(c, next_line(state, style::font_body), ui::raw(m.pen_line.data()), style::font_body, style::text_soft);
        const Rect16 dot(int16_t(col.Left() + col.Width() - style::pad - style::spool_l), int16_t(col.Top() + style::pad_s), style::spool_l, style::spool_l);
        if (m.pen_colour && c.touches(dot)) {
            c.round(dot, style::pill(dot.Height()), *m.pen_colour);
            c.border(dot, style::pill(dot.Height()), style::text_muted, style::line_w); // un stylo noir se voit sur la carte
        }
    }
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
    if (m.pen) { // « Vitesse » comme une impression, « Appui » (sa feuille : − et +), rien à la place d'Ajuster
        ui::value(c, printing_button(0), { .label = ui::tr(N_("Speed")), .value = ui::raw(m.speed.data()) }, ui::state(m.chrome.focus, Tag::tag_speed, m.speed_on));
        ui::value(c, printing_button(1), { .label = ui::tr(N_("Pressure")), .value = ui::raw(m.pressure.data()) }, ui::state(m.chrome.focus, Tag::tag_live_z, m.live_z_on));
    } else {
        ui::value(c, printing_button(0), { .label = ui::tr(N_("Speed")), .value = ui::raw(m.speed.data()) }, ui::state(m.chrome.focus, Tag::tag_speed, m.speed_on));
        ui::value(c, printing_button(1), { .label = ui::tr(N_("Live Z")), .value = ui::raw(m.live_z.data()) }, ui::state(m.chrome.focus, Tag::tag_live_z, m.live_z_on));
        ui::button(c, printing_button(2), { .label = m.adjust, .look = ui::Look::card }, ui::state(m.chrome.focus, Tag::tag_adjust, m.adjust_on));
    }
    // UI-53 : « Pause » garde le focus pendant la mise en pause et la reprise (grisée, sans effet) : il se voit
    ui::button(c, printing_button(3), { .label = m.pause, .look = ui::Look::card }, { .focused = m.chrome.focus == Tag::tag_pause, .disabled = !m.pause_on });
    ui::button(c, printing_button(4), { .label = m.stop, .look = m.stop_danger ? ui::Look::danger : ui::Look::card }, ui::state(m.chrome.focus, Tag::tag_stop, m.stop_on));
}

} // namespace od3d
