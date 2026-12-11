/// @file
#include "page_calibrations_od3d.hpp"

#include <algorithm>

namespace od3d {

namespace {

    constexpr int16_t lh = style::line_h(style::font_body);

    // style-debut: en attente du socle (ui::progress_note sur plusieurs lignes : le texte au-dessus de la barre)
    void progress_lines(ui::Canvas &c, Rect16 r, const ui::Text &text, int8_t percent, uint8_t spin, uint8_t lines) {
        if (!c.touches(r)) {
            return;
        }
        const int16_t tx = r.Left() + style::pad + style::icon_tile + style::pad;
        const uint16_t tw = uint16_t(r.Left() + r.Width() - style::pad - tx);
        ui::spinner(c, Rect16(r.Left() + style::pad, r.Top(), style::icon_tile, style::icon), spin, percent);
        std::span<const char> s = c.frame().chars(text);
        uint8_t i = 0;
        for (; i + 1 < lines && !s.empty(); ++i) {
            const size_t n = size_t(std::find(s.begin(), s.end(), '\n') - s.begin());
            c.text(Rect16(tx, int16_t(r.Top() + lh * i), tw, lh), s.first(n), style::font_body, style::text_soft);
            s = n < s.size() ? s.subspan(n + 1) : std::span<const char> {};
        }
        if (percent >= 0) { // la barre sous la dernière ligne du texte
            ui::bar(c, Rect16(tx, int16_t(r.Top() + lh * std::max<uint8_t>(i, 1) + (lh - style::h_bar) / 2), tw, style::h_bar), uint8_t(percent));
        }
    }
    // style-fin

    void foot_buttons(ui::Canvas &c, const MeasureFoot &f, uint8_t focus) {
        for (uint8_t i = 0; i < f.buttons.size(); ++i) {
            if (!f.buttons[i].label.empty()) {
                ui::button(c, foot_button(i), f.buttons[i], ui::state(focus, uint8_t(tag_foot + i), f.enabled & (1u << i)));
            }
        }
    }

    /// Un puits : corps, plage calée à droite, puis le titre (« ... » s'il touche la plage) et les légendes avant elle
    void well(ui::Canvas &c, Rect16 r, const ui::Text &title, const ui::Text &range, std::span<const ui::Legend> legend = {}) {
        ui::panel(c, r, { .note = range, .look = ui::Look::well });
        const Rect16 head = ui::panel_head(r);
        if (!c.touches(head)) {
            return;
        }
        const size_t n = range.empty() ? 0 : ui::glyphs(c.frame().chars(range));
        const Rect16 rest = layout::before(head, int16_t(n * style::char_w(style::font_body)), n ? style::gap : 0);
        ui::label(c, rest, title, style::font_body, style::text_muted);
        if (!legend.empty()) {
            ui::legend(c, rest, legend);
        }
    }

    /// Barres en colonnes égales sur une ligne de base ; une barre neutre (pas encore mesurée) prend normal
    void bars(ui::Canvas &c, Rect16 r, std::span<const BarSpec> list, Color normal) {
        if (!c.touches(r) || list.empty()) {
            return;
        }
        const Rect16 base = layout::bottom(r, style::line_w);
        c.fill(base, style::line);
        const Rect16 room = layout::above(r, style::line_w, 0);
        for (size_t i = 0; i < list.size(); ++i) {
            const Rect16 slot = layout::column(room, uint8_t(list.size()), uint8_t(i), style::gap_s);
            const int16_t h = int16_t(room.Height() * list[i].percent / 100);
            c.fill(layout::bottom(slot, h), list[i].tone == style::Tone::neutral ? normal : style::tone_color(list[i].tone));
        }
    }

    /// Les lignes de texte sous une valeur dans un panneau (corps r, valeur haute de used px)
    Rect16 line_under(Rect16 r, int16_t used, uint8_t i) {
        return Rect16(r.Left() + style::pad, int16_t(r.Top() + used + lh * i), uint16_t(r.Width() - 2 * style::pad), lh);
    }

} // namespace

// ---- Commun ----

ui::ButtonSpec action_button(bool busy, const char *msgid, const img::Resource *icon) {
    return busy ? ui::ButtonSpec { .label = ui::tr(N_("Cancel")), .icon = &img::cancel_16x16, .look = ui::Look::outline }
                : ui::ButtonSpec { .label = ui::tr(msgid), .icon = icon, .look = ui::Look::primary };
}

void draw_foot(ui::Canvas &c, const MeasureFoot &f, const ui::Chrome &chrome) {
    const Rect16 r = layout::note(f.lines);
    if (!f.busy) {
        ui::note(c, r, f.note, f.tone, f.lines);
    } else if (f.lines < 2) {
        ui::progress_note(c, r, f.note, f.percent, chrome.spin);
    } else {
        progress_lines(c, r, f.note, f.percent, chrome.spin, f.lines);
    }
    foot_buttons(c, f, chrome.focus);
}

uint8_t wrap(std::span<char> text, size_t max, uint8_t max_lines) {
    const auto glyph = [](char ch) { return (ch & 0xC0) != 0x80; }; // pas la suite d'un caractère sur plusieurs octets
    uint8_t lines = 1;
    size_t used = 0, space = 0; // caractères de la ligne ; position de la dernière espace + 1 (0 : aucune)
    size_t since_space = 0; // caractères depuis cette espace
    for (size_t i = 0; i < text.size() && text[i]; ++i) {
        const char ch = text[i];
        if (ch == '\n') {
            ++lines;
            used = space = since_space = 0;
            continue;
        }
        if (!glyph(ch)) {
            continue;
        }
        ++used;
        ++since_space;
        if (ch == ' ') {
            space = i + 1;
            since_space = 0;
        }
        if (used > max && space && lines < max_lines) {
            text[space - 1] = '\n'; // la ligne finit à la dernière espace
            ++lines;
            used = since_space;
            space = 0;
        }
    }
    return lines;
}

// ---- Réponse du ventilateur ----

void draw_fan(ui::Canvas &c, const FanModel &m) {
    c.background(ui::Ground::page);
    const Rect16 values = fan_values();
    ui::value(c, layout::column(values, 2, 0), { .label = ui::tr(N_("Rise time")), .value = m.rise, .big = true }, {});
    ui::value(c, layout::column(values, 2, 1), { .label = ui::tr(N_("Fan lead")), .value = m.lead, .sub = m.rpm }, {});
    const ui::Legend threshold[] = { { style::warning, ui::raw("90 %") } };
    well(c, fan_well(), ui::tr(N_("Part fan speed")), m.range, threshold);
    draw_foot(c, m.foot, m.chrome);
}

// ---- Amortissement ----

void draw_damping(ui::Canvas &c, const DampingModel &m) {
    c.background(ui::Ground::page);
    const Rect16 values = damping_values();
    for (uint8_t i = 0; i < m.axes.size(); ++i) {
        ui::ValueSpec axis = m.axes[i];
        axis.mark = i ? style::curve_blue : style::accent; // la couleur de sa courbe
        ui::value(c, layout::column(values, 2, i), axis, ui::State { .disabled = !m.measured[i] });
    }
    const ui::Legend legend[] = { { style::accent, ui::raw("X") }, { style::curve_blue, ui::raw("Y") } };
    well(c, damping_well(), ui::tr(N_("Spectrum")), m.range, legend);
    draw_foot(c, m.foot, m.chrome);
}

// ---- Dilatation de la buse ----

void draw_expansion(ui::Canvas &c, const ExpansionModel &m) {
    c.background(ui::Ground::page);
    const Rect16 left = expansion_panel();
    if (c.touches(left)) {
        const ui::Skin s = ui::skin(ui::Look::card, {}, c.ground());
        ui::body(c, left, s);
        const int16_t used = ui::value_lines(c, left, m.slope, s);
        ui::label(c, line_under(left, used, 0), m.at_250, style::font_body, style::text);
        ui::label(c, line_under(left, used, 1), m.spread, style::font_body, style::text_muted);
    }
    const ui::Legend legend[] = { { style::accent, ui::tr(N_("up")) }, { style::curve_blue, ui::tr(N_("back")) }, { style::text_faint, ui::raw("Prusa") } };
    well(c, expansion_well(), {}, {}, legend);
    // Les paliers sous l'axe des températures
    const Rect16 chart = expansion_chart();
    constexpr float ticks[] = { 170.f, 215.f, 260.f };
    constexpr const char *tick_text[] = { "170", "215", "260" };
    for (size_t i = 0; i < std::size(ticks); ++i) {
        const int16_t x = int16_t(chart.Left() + (ticks[i] - expansion_t0) / (expansion_t1 - expansion_t0) * float(chart.Width() - 1));
        const Rect16 r(int16_t(x - 2 * style::char_w(style::font_body)), int16_t(chart.Top() + chart.Height()), uint16_t(4 * style::char_w(style::font_body)), lh);
        ui::label(c, r, ui::raw(tick_text[i]), style::font_body, style::text_muted, Align_t::Center());
    }
    draw_foot(c, m.foot, m.chrome);
}

// ---- Accélération du filament ----

void draw_e_jump(ui::Canvas &c, const EJumpModel &m) {
    c.background(ui::Ground::page);
    const Rect16 left = e_jump_panel();
    if (c.touches(left)) {
        const ui::Skin s = ui::skin(ui::Look::card, {}, c.ground());
        ui::body(c, left, s);
        const ui::Skin off = ui::skin(ui::Look::card, ui::State { .disabled = true }, c.ground()); // pas mesuré : les valeurs de Prusa
        for (uint8_t i = 0; i < m.values.size(); ++i) {
            ui::value_lines(c, layout::row(left, 3, i, 0), m.values[i], m.measured ? s : off);
        }
    }
    well(c, e_jump_well(), ui::tr(N_("Jump steps")), m.range);
    const Rect16 chart = chart_area(e_jump_well());
    bars(c, chart, std::span(m.bars.data(), std::min<size_t>(m.bar_count, m.bars.size())), style::secondary);
    if (m.saved >= 0 && c.touches(chart)) { // le saut gardé, marge comprise
        const int16_t up = int16_t((chart.Height() - style::line_w) * m.saved / 100);
        c.fill(Rect16(chart.Left(), int16_t(chart.Top() + chart.Height() - style::line_w - up - style::border_w / 2), chart.Width(), style::border_w), style::accent);
    }
    draw_foot(c, m.foot, m.chrome);
}

// ---- Vitesses critiques ----

void draw_speed(ui::Canvas &c, const SpeedModel &m) {
    c.background(ui::Ground::page);
    for (uint8_t a = 0; a < m.axes.size(); ++a) {
        const SpeedModel::Axis &axis = m.axes[a];
        const Rect16 r = speed_well(a);
        ui::panel(c, r, { .title = axis.title, .note = axis.note, .note_tone = axis.note_tone, .look = ui::Look::well });
        bars(c, chart_area(r), std::span(axis.bars.data(), std::min<size_t>(m.bar_count, axis.bars.size())), style::text_faint);
    }
    draw_foot(c, m.foot, m.chrome);
}

// ---- Modèle thermique ----

void draw_mpc(ui::Canvas &c, const MpcModel &m) {
    c.background(ui::Ground::page);
    const Rect16 inner = ui::panel(c, mpc_panel(), { .title = ui::tr(N_("Thermal model")), .note = m.temp });
    ui::steps(c, inner, m.steps);
    draw_foot(c, m.foot, m.chrome);
}

// ---- Essai de la sécurité collision ----

void draw_hit(ui::Canvas &c, const HitModel &m) {
    c.background(ui::Ground::page);
    ui::note(c, layout::top(style::page, hit_info_lines * lh), m.info, style::Tone::neutral, hit_info_lines);
    const Rect16 card = hit_card();
    if (c.touches(card)) {
        const ui::Skin s = ui::skin(ui::Look::card, {}, c.ground());
        ui::body(c, card, s);
        for (uint8_t i = 0; i < m.values.size(); ++i) {
            ui::value_lines(c, layout::column(card, 3, i, 0), m.values[i], s);
        }
    }
    draw_foot(c, m.foot, m.chrome);
}

// ---- PA ----

void draw_pa(ui::Canvas &c, const PaModel &m) {
    c.background(ui::Ground::page);
    const Rect16 left = pa_panel();
    if (c.touches(left)) {
        const ui::Skin s = ui::skin(ui::Look::card, {}, c.ground());
        ui::body(c, left, s);
        const int16_t used = ui::value_lines(c, left, m.value, m.measured ? s : ui::skin(ui::Look::card, ui::State { .disabled = true }, c.ground()));
        ui::label(c, line_under(left, used, 0), m.spool, style::font_body, style::text_muted);
        ui::label(c, line_under(left, used, 1), m.alert, style::font_body, style::warning);
    }
    ui::panel(c, pa_well(), { .look = ui::Look::well });
    if (m.curve) {
        const Color marks[] = { style::curve_blue, style::accent, style::danger }; // les couleurs des courbes : bas, meilleur, haut
        std::array<ui::Legend, 3> legend;
        for (uint8_t i = 0; i < legend.size(); ++i) {
            legend[i] = { (m.waves & (1u << i)) ? marks[i] : style::text_faint, m.k[i] };
        }
        ui::legend(c, ui::panel_head(pa_well()), legend);
    } else {
        ui::label(c, pa_curve(), ui::tr(N_("No force curve yet")), style::font_body, style::text_muted, Align_t::Center());
    }
    for (uint8_t i = 0; i < m.toggles.size(); ++i) {
        ui::button(c, pa_toggle(i), m.toggles[i], ui::state(m.chrome.focus, uint8_t(PaModel::tag_wins + i), m.toggles_enabled & (1u << i)));
    }
    draw_foot(c, m.foot, m.chrome);
}

void draw_pa_lines(ui::Canvas &c, const PaLinesModel &m) {
    c.background(ui::Ground::page);
    ui::note(c, layout::top(style::page, pa_help_lines * lh), m.help, style::Tone::neutral, pa_help_lines);
    for (uint8_t i = 0; i < std::min<uint8_t>(m.count, PaLinesModel::max_lines); ++i) {
        ui::button(c, pa_line(i), { .label = m.lines[i], .look = i == m.saved ? ui::Look::selected : ui::Look::card }, ui::state(m.chrome.focus, uint8_t(tag_body + i)));
    }
}

// ---- Assistant ----

void draw_assistant(ui::Canvas &c, const AssistantModel &m) {
    c.background(ui::Ground::page);
    if (m.info_lines > 1) {
        ui::note(c, layout::top(style::page, m.info_lines * lh), m.info, style::Tone::neutral, m.info_lines);
    } else {
        ui::label(c, layout::top(style::page, lh), m.info, style::font_body, style::text_soft); // toute la largeur : 51 caractères
        for (uint8_t i = 0; i < std::min<uint8_t>(m.tile_count, AssistantModel::max_tiles); ++i) {
            const AssistantModel::Tile &t = m.tiles[i];
            const ui::ButtonSpec spec {
                .label = t.name,
                .dot = t.has_dot ? std::optional<style::Tone>(t.dot) : std::nullopt,
                .look = t.failed ? ui::Look::danger : t.running ? ui::Look::raised : ui::Look::card,
            };
            ui::button(c, assistant_tile(i), spec, ui::state(m.chrome.focus, uint8_t(tag_body + i), t.has_dot)); // sans objet : éteinte
        }
    }
    foot_buttons(c, m.foot, m.chrome.focus);
}

} // namespace od3d
