/// @file
#include "page_calibrations_od3d.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace od3d {

namespace {

    constexpr int16_t lh = style::line_h(style::font_body);


    void foot_buttons(ui::Canvas &c, const MeasureFoot &f, uint8_t focus) {
        for (uint8_t i = 0; i < f.buttons.size(); ++i) {
            if (!f.buttons[i].label.empty()) {
                ui::ButtonSpec spec = f.buttons[i];
                // Une seule action principale : la suite logique (« Appliquer ») la prend à « Démarrer »
                if (f.next && (f.enabled & (1u << f.next)) && (i == f.next || spec.look == ui::Look::primary)) {
                    spec.look = i == f.next ? ui::Look::primary : ui::Look::raised;
                }
                ui::button(c, foot_button(f, i), spec, ui::state(focus, uint8_t(tag_foot + i), f.enabled & (1u << i)));
            }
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

    /// La 2e ligne d'un tampon (après le premier '\n'), vide sans elle
    const char *second_line(const char *s) {
        while (*s && *s++ != '\n') {
        }
        return s;
    }

    /// r sans pad à gauche ni à droite : où sont les textes d'une carte
    Rect16 sides(Rect16 r) {
        return layout::before(layout::after(r, style::pad, 0), style::pad, 0);
    }

    /// Un puits encore vide : à quoi sert la mesure
    void purpose(ui::Canvas &c, Rect16 r, const char *msgid) {
        centred_text(c, r, ui::tr(msgid), style::text_soft, Align_t::Center());
    }

    /// Une carte de valeur de deux lignes : ce qui la précise (sub) est à droite de la valeur, ou de l'étiquette s'il ne tient pas
    /// à côté d'elle
    [[gnu::noinline]] void value_card(ui::Canvas &c, Rect16 r, const ui::ValueSpec &spec, const ui::Text &sub) {
        if (!c.touches(r)) {
            return;
        }
        const ui::Skin s = ui::skin(ui::Look::card, {}, c.ground());
        ui::body(c, r, s);
        constexpr style::FontRole big = style::font_value;
        const int16_t value_top = int16_t(r.Top() + ui::value_lines(c, r, spec, s, true) - style::line_h(big));
        const int16_t value_w = ui::width(c.frame().chars(spec.value), big);
        Rect16 room = layout::after(sides(r), value_w);
        int16_t y = int16_t(value_top + style::ink_bottom(big) - style::ink_bottom(style::font_body)); // sur la même ligne d'écriture
        if (ui::width(c.frame().chars(sub)) > room.Width()) {
            room = layout::after(sides(r), int16_t(ui::width(c.frame().chars(spec.label)) + style::pad)); // son carré de légende
            y = int16_t(value_top + style::line_w - lh);
        }
        ui::label(c, Rect16(room.Left(), y, room.Width(), lh), sub, style::font_body, style::text_soft, Align_t::RightCenter());
    }

} // namespace

void well(ui::Canvas &c, Rect16 r, const ui::Text &title, const ui::Text &range, std::span<const ui::Legend> legend) {
    ui::panel(c, r, { .title = title, .note = range, .look = ui::Look::well });
    ui::legend(c, title.empty() && range.empty() ? ui::panel_head(r) : second_head(r), legend);
}

// ---- Commun ----

void centred_text(ui::Canvas &c, Rect16 r, const ui::Text &t, Color fg, Align_t align, std::optional<Color> soft) {
    if (!c.touches(r)) {
        return;
    }
    const std::span<const char> s = c.frame().chars(t);
    const uint8_t n = ui::line_count({ s.data(), s.size() }, r.Width());
    ui::paragraph(c, layout::lines(r, std::min(n, uint8_t(r.Height() / lh))), t, style::font_body, fg, UINT8_MAX, align, soft);
}

uint8_t foot_has(const MeasureFoot &f) {
    uint8_t has = f.busy;
    for (uint8_t k = 0; k < f.buttons.size(); ++k) {
        has |= uint8_t(!f.buttons[k].label.empty() << k);
    }
    return has;
}
Rect16 foot_button(const MeasureFoot &f, uint8_t i) {
    return foot_button(i, foot_has(f));
}

Rect16 note_rect(const char *text, uint8_t lines, bool bar) {
    return layout::lines(note_slot(lines), std::clamp<uint8_t>(uint8_t((text ? ui::line_count(text, note_w) : 0) + bar), 1, lines));
}

void draw_note(ui::Canvas &c, const char *text, uint8_t lines, style::Tone tone, bool busy, int8_t percent, uint8_t spin) {
    if (!c.touches(note_slot(lines))) {
        return;
    }
    // « Le verdict. Le geste. » : la suite à la ligne, en texte doux comme après un '\n', si la note tient encore
    std::array<char, 192> split;
    if (const char *end = text && !busy && tone != style::Tone::neutral && !strchr(text, '\n') ? strstr(text, ". ") : nullptr;
        end && (isupper(uint8_t(end[2])) || uint8_t(end[2]) >= 0x80) && strlen(text) < split.size()) { // une majuscule : pas une abréviation
        strlcpy(split.data(), text, split.size());
        split[size_t(end + 1 - text)] = '\n';
        if (ui::line_count(split.data(), note_w) <= lines) {
            text = split.data();
        }
    }
    const Rect16 r = note_rect(text, lines, busy && percent >= 0);
    if (busy) {
        ui::progress_note(c, r, ui::raw(text), percent, spin, uint8_t(r.Height() / lh));
        return;
    }
    ui::note(c, r, {}, tone); // l'icône
    ui::paragraph(c, layout::before(layout::after(r, layout::text_indent, 0), style::pad, 0), ui::raw(text), style::font_body,
        tone == style::Tone::neutral ? style::text_soft : style::tone_text(tone), UINT8_MAX, Align_t::LeftCenter(), style::text_soft);
}

Rect16 note_ring(const MeasureFoot &f) {
    const Rect16 n = note_rect(f.note.chars, f.lines, f.busy && f.percent >= 0);
    return Rect16(n.Left() + style::pad, n.Top(), style::icon_tile, style::icon);
}

ui::ButtonSpec action_button(bool busy, const char *msgid, const img::Resource *icon) {
    return busy ? ui::ButtonSpec { .label = ui::tr(N_("Cancel")), .icon = &img::cancel_16x16, .look = ui::Look::outline }
                : ui::ButtonSpec { .label = ui::tr(msgid), .icon = icon, .look = ui::Look::primary };
}

void draw_foot(ui::Canvas &c, const MeasureFoot &f, const ui::Chrome &chrome) {
    draw_note(c, f.note.chars, f.lines, f.tone, f.busy, f.percent, chrome.spin);
    foot_buttons(c, f, chrome.focus);
}

// ---- Réponse du ventilateur ----

void draw_fan(ui::Canvas &c, const FanModel &m) {
    c.background(ui::Ground::page);
    // Le régime à 100 % est celui de la montée mesurée, à côté d'elle
    const bool measured = !c.frame().chars(m.rpm).empty();
    value_card(c, layout::row(fan_values(), 2, 0), { .label = ui::tr(N_("Rise time")), .value = m.rise, .big = true, .absent = !measured }, m.rpm);
    value_card(c, layout::row(fan_values(), 2, 1), { .label = ui::tr(N_("Fan lead")), .value = m.lead, .big = true }, {});
    const ui::Legend threshold[] = { { style::warning, ui::tr(N_("90% reached")) } };
    well(c, fan_well(), ui::tr(N_("Print fan speed")), m.range, std::span(threshold).first(measured)); // le trait jaune n'est là qu'après la mesure
    if (!m.curve) {
        purpose(c, fan_curve(), N_("Starts the fan in time for bridges."));
    }
    draw_foot(c, m.foot, m.chrome);
}

// ---- Amortissement ----

void draw_damping(ui::Canvas &c, const DampingModel &m) {
    c.background(ui::Ground::page);
    for (uint8_t i = 0; i < m.axes.size(); ++i) {
        ui::ValueSpec axis = m.axes[i];
        axis.mark = i ? style::curve_green : style::curve_blue; // la couleur de sa courbe, sa légende (DESIGN-2 : fixe, jamais l'accent)
        axis.sub = {};
        axis.absent = !m.measured[i];
        value_card(c, layout::row(damping_values(), 2, i), axis, m.axes[i].sub);
    }
    well(c, damping_well(), ui::tr(N_("Vibrations")), m.range);
    if (!m.curve) {
        purpose(c, damping_curves(), N_("For sharper corners, with fewer ripples."));
    }
    draw_foot(c, m.foot, m.chrome);
}

// ---- Dilatation de la buse ----

void draw_expansion(ui::Canvas &c, const ExpansionModel &m) {
    c.background(ui::Ground::page);
    const Rect16 left = expansion_panel();
    if (c.touches(left)) {
        const ui::Skin s = ui::skin(ui::Look::card, {}, c.ground());
        ui::body(c, left, s);
        // La pente ; dessous, sous un trait, ce qu'elle change et sa précision
        const uint8_t n = uint8_t(!c.frame().chars(m.at_250).empty() + !c.frame().chars(m.spread).empty());
        const int16_t used = ui::value_lines(c, left, m.slope, s, n == 0);
        if (n) {
            const Rect16 rest = sides(layout::below(left, used, style::gap_s)), lines = layout::lines(rest, n);
            c.fill(layout::top(rest, style::line_w), style::line);
            ui::label(c, layout::top(lines, lh), m.at_250, style::font_body, style::text);
            ui::label(c, layout::below(lines, lh, 0), m.spread, style::font_body, style::text_muted);
        }
    }
    if (!m.curve) {
        ui::panel(c, expansion_well(), { .look = ui::Look::well });
        purpose(c, sides(expansion_well()), N_("Keeps the first layer at the right height when the nozzle is hot."));
        draw_foot(c, m.foot, m.chrome);
        return;
    }
    // La droite ajustée (trait blanc) se comprend seule : quatre légendes ne tiennent pas, « aller » disparaissait (n° 109)
    const ui::Legend legend[] = { { style::curve_blue, ui::tr(N_("up")) }, { style::curve_green, ui::tr(N_("back")) }, { style::text_faint, ui::raw("Prusa") } };
    well(c, expansion_well(), {}, {}, legend);
    // Les paliers sous l'axe des températures
    const Rect16 chart = expansion_chart();
    constexpr float ticks[] = { 170.f, 215.f, 260.f };
    constexpr const char *tick_text[] = { "170\xC2\xB0", "215\xC2\xB0", "260\xC2\xB0" };
    for (size_t i = 0; i < std::size(ticks); ++i) {
        const int16_t x = int16_t(chart.Left() + (ticks[i] - expansion_t0) / (expansion_t1 - expansion_t0) * float(chart.Width() - 1));
        const int16_t w = int16_t(text::width(tick_text[i]));
        const Rect16 r(int16_t(x - w / 2), int16_t(chart.Top() + chart.Height()), uint16_t(w), lh);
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
        // Le saut sûr sur une ligne, son étiquette et sa valeur face à face : la place gagnée va autour des traits
        const Rect16 all = layout::above(layout::below(left, style::ring, 0), style::ring, 0);
        const Rect16 jump = sides(layout::top(all, int16_t((all.Height() - 2 * lh) / 3)));
        Rect16 line = layout::centered(jump, jump.Width(), style::line_h(style::font_title));
        ui::label(c, line, m.values[0].value, m.measured ? style::font_title : style::font_body, m.measured ? style::text_strong : style::text_muted, Align_t::RightCenter());
        if (m.saved >= 0) { // le carré blanc de la légende : le trait du graphique
            c.fill(layout::centered(layout::left(line, style::pad_s), style::pad_s, style::pad_s), style::text_strong);
            line = layout::after(line, style::pad_s, style::gap_s);
        }
        ui::label(c, line, m.values[0].label, style::font_body, s.fg_soft);
        for (uint8_t i = 1; i < m.values.size(); ++i) { // jamais éteintes : sans mesure, celles de Prusa servent
            const Rect16 row = layout::row(layout::below(all, jump.Height(), 0), 2, uint8_t(i - 1), 0);
            ui::value_lines(c, row, m.values[i], s, true);
            c.fill(sides(layout::top(row, style::line_w)), style::line);
        }
    }
    well(c, e_jump_well(), ui::tr(N_("Jump steps")), m.range);
    const Rect16 chart = low_chart_area(e_jump_well());
    bars(c, chart, std::span(m.bars.data(), std::min<size_t>(m.bar_count, m.bars.size())), style::secondary);
    if (m.stepped) {
        const ui::Legend states[] = { { style::ok, ui::tr(N_("passes")) }, { style::warning, ui::tr(N_("doubt")) }, { style::danger, ui::tr(N_("stalls")) } };
        ui::legend(c, second_head(e_jump_well()), states);
    }
    if (m.saved >= 0 && c.touches(chart)) { // le saut gardé, marge comprise
        const int16_t up = int16_t((chart.Height() - style::line_w) * m.saved / 100);
        c.fill(Rect16(chart.Left(), int16_t(chart.Top() + chart.Height() - style::line_w - up - style::border_w / 2), chart.Width(), style::border_w), style::text_strong);
    }
    draw_foot(c, m.foot, m.chrome);
}

// ---- Vitesses critiques ----

void draw_speed(ui::Canvas &c, const SpeedModel &m) {
    c.background(ui::Ground::page);
    if (!m.curve) {
        const Rect16 both = measure_body(speed_lines);
        ui::panel(c, both, { .note = m.axes[0].note, .look = ui::Look::well });
        purpose(c, sides(both), N_("Finds the speeds that make the printer vibrate."));
    }
    for (uint8_t a = 0; m.curve && a < m.axes.size(); ++a) {
        const SpeedModel::Axis &axis = m.axes[a];
        const Rect16 r = speed_well(a), chart = low_chart_area(r), note = second_head(r);
        ui::panel(c, r, { .title = axis.title, .look = ui::Look::well });
        // Le verdict ; cinq vitesses à éviter prennent une 2e ligne, sur le haut des barres
        bars(c, chart, std::span(axis.bars.data(), std::min<size_t>(m.bar_count, axis.bars.size())), style::text_faint);
        ui::paragraph(c, layout::join(note, chart), axis.note, style::font_body, axis.note_tone == style::Tone::neutral ? style::text_muted : style::tone_text(axis.note_tone), 2);
    }
    draw_foot(c, m.foot, m.chrome);
}

// ---- Modèle thermique ----

void draw_mpc(ui::Canvas &c, const MpcModel &m) {
    c.background(ui::Ground::page);
    const Rect16 inner = ui::panel(c, mpc_panel(), { .title = ui::tr(N_("Thermal model")), .note = m.temp });
    for (uint8_t i = 0; i < m.steps.size(); ++i) { // réparties sur la hauteur du panneau
        ui::steps(c, layout::lines(layout::row(inner, uint8_t(m.steps.size()), i, 0), 1), std::span(&m.steps[i], 1));
    }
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
        // Tout au milieu ensemble : la valeur sans la ligne de l'alerte, puis l'alerte juste dessous
        const Rect16 upper = layout::above(left, c.frame().chars(m.alert).empty() ? 0 : lh, 0);
        ui::ValueSpec value = m.value;
        value.absent = !m.lit;
        const int16_t used = ui::value_lines(c, upper, value, s, true);
        ui::label(c, layout::top(layout::below(sides(left), used, 0), lh), m.alert, style::font_body, style::warning);
    }
    ui::panel(c, pa_well(), { .look = ui::Look::well });
    if (m.curve) {
        // Le K retenu d'abord, avec son mot ; dessous les essais de part et d'autre et la vitesse demandée à l'extrudeur. Les
        // couleurs des courbes : jamais l'accent (DESIGN-2) ; éteinte : cette courbe manque
        const auto mark = [&](uint8_t i, Color color) { return ui::Legend { (m.waves & (1u << i)) ? color : style::text_faint, m.k[i] }; };
        const ui::Legend best[] = { mark(1, style::curve_green) };
        const ui::Legend others[] = { mark(0, style::curve_blue), mark(2, style::danger), { style::curve_grey, ui::tr(N_("requested")) } };
        ui::label(c, ui::panel_head(pa_well()), ui::tr(N_("Force")), style::font_body, style::text_muted);
        ui::legend(c, ui::panel_head(pa_well()), best);
        ui::legend(c, second_head(pa_well()), others);
    } else {
        purpose(c, sides(pa_well()), N_("For clean corners: the filament stops and starts at the right moment."));
    }
    for (uint8_t i = 0; i < m.toggles.size(); ++i) {
        ui::button(c, pa_toggle(i), m.toggles[i], ui::state(m.chrome.focus, uint8_t(PaModel::tag_wins + i), m.toggles_enabled & (1u << i)));
    }
    draw_foot(c, m.foot, m.chrome);
}

void draw_pa_lines(ui::Canvas &c, const PaLinesModel &m) {
    constexpr int16_t number_h = style::line_h(style::font_title);
    constexpr int16_t dy = style::middle(pa_line(0), number_h + lh, style::font_title, style::font_body) - pa_line(0).Top();
    c.background(ui::Ground::page);
    ui::note(c, layout::top(style::page, pa_help_lines * lh), m.help, style::Tone::neutral, pa_help_lines);
    for (uint8_t i = 0; i < std::min<uint8_t>(m.count, PaLinesModel::max_lines); ++i) {
        // Le numéro compté sur la plaque, en gras ; son K dessous
        const Rect16 r = pa_line(i);
        const ui::Look look = i == m.saved ? ui::Look::selected : ui::Look::card;
        const ui::State st = ui::state(m.chrome.focus, uint8_t(tag_body + i));
        ui::button(c, r, { .look = look }, st);
        ui::label(c, Rect16(r.Left(), int16_t(r.Top() + dy), r.Width(), number_h), m.lines[i], style::font_title, style::text_strong, Align_t::Center());
        ui::label(c, Rect16(r.Left(), int16_t(r.Top() + dy + number_h), r.Width(), lh), ui::raw(second_line(m.lines[i].chars)), style::font_body, ui::skin(look, st, c.ground()).fg_soft, Align_t::Center());
    }
}

// ---- Assistant ----

namespace {
    /// Le repère d'une case, au bord droit de in
    void assistant_mark(ui::Canvas &c, Rect16 in, AssistantModel::Mark mark, ui::State st) {
        using Mark = AssistantModel::Mark;
        static_assert(uint8_t(Mark::running) == uint8_t(ui::StepSpec::Mark::current) && uint8_t(Mark::skipped) == uint8_t(ui::StepSpec::Mark::skipped));
        if (mark == Mark::manual) {
            ui::accessory(c, point_i16_t { int16_t(in.Left() + in.Width() - ui::accessory_w(ui::Accessory::chevron)), int16_t(in.Top() + in.Height() / 2) }, ui::Accessory::chevron, st);
        } else if (mark != Mark::none) { // haut d'une ligne de texte : ui::steps ne dessine rien dans moins
            const ui::StepSpec spec { .mark = ui::StepSpec::Mark(mark) };
            ui::steps(c, layout::centered(layout::right(in, style::icon), style::icon, lh), std::span(&spec, 1));
        }
    }

    /// Les étapes d'une consigne depuis y : une phrase par étape, un peu d'air entre deux (rien entre les lignes d'une même
    /// phrase) ; rend leur hauteur, sans rien peindre si paint est faux
    int16_t assistant_steps(ui::Canvas &c, int16_t x, int16_t y, const ui::Text &t, bool paint) {
        const std::span<const char> s = c.frame().chars(t);
        const std::string_view all(s.data(), s.size());
        int16_t h = 0;
        for (size_t at = 0; at < all.size();) {
            const text::Line l = text::next_line(all, at, note_w);
            if (paint) {
                c.text(Rect16(x, int16_t(y + h), uint16_t(note_w), lh), s.subspan(l.begin, l.end - l.begin), style::font_body, style::text, Align_t::LeftCenter());
            }
            h += lh + (l.end < all.size() && all[l.end] == '\n' ? style::gap_s + style::ring : 0);
            at = l.next;
        }
        return h;
    }

    void assistant_case(ui::Canvas &c, Rect16 r, const AssistantModel::Tile &t, ui::State st) {
        if (!c.touches(r)) {
            return;
        }
        using Mark = AssistantModel::Mark;
        const ui::Skin skin = ui::skin(t.mark == Mark::failed ? ui::Look::danger : t.checked || t.mark == Mark::running ? ui::Look::selected
                                                                                                                        : ui::Look::card,
            st, c.ground());
        ui::body(c, r, skin);
        assistant_mark(c, sides(r), t.mark, st);
        const Rect16 text = layout::lines(assistant_text(r), 2);
        ui::label(c, layout::top(text, lh), t.name, style::font_body, skin.fg);
        ui::label(c, layout::bottom(text, lh), t.sub, style::font_body, t.checked && !st.disabled ? style::text_soft : skin.fg_soft);
    }

    /// La série en cours, à la place du premier bouton ; l'avancement est dans la case du test (« En cours · 54 % »)
    void assistant_status(ui::Canvas &c, Rect16 r, const MeasureFoot &f) {
        if (!c.touches(r)) {
            return;
        }
        ui::body(c, r, ui::skin(ui::Look::well, {}, c.ground()));
        centred_text(c, r, f.note, style::text, Align_t::Center());
    }
} // namespace

Rect16 assistant_button(const AssistantModel &m, uint8_t i) {
    constexpr int16_t turn_w = img::arrow_right_10x16.w + text::width("1/3") + 3 * style::pad_s;
    if (i == assistant_turn) {
        return layout::right(layout::footer, turn_w);
    }
    const uint8_t has = foot_has(m.foot);
    if (m.wide) {
        return foot_button(i, has);
    }
    constexpr Rect16 room = layout::before(layout::footer, turn_w, style::gap_s); // l'écart des cases, au-dessus
    if (m.pages == 1 || has != all_buttons) {
        return foot_button(i, has, m.pages == 1 ? layout::footer : room, style::gap_s);
    }
    return m.foot.busy ? layout::share(room, { 15, 15, 13 }, i, style::gap_s) : layout::share(room, { 15, 14, 14 }, i, style::gap_s); // « Sauter ce test », « Tout démarrer » : une ligne
}

void draw_assistant(ui::Canvas &c, const AssistantModel &m) {
    c.background(ui::Ground::page);
    if (m.wide) {
        // La consigne au milieu de sa carte : le geste en gras, puis ses étapes, une par ligne
        const Rect16 card = layout::body(0);
        ui::body(c, card, ui::skin(ui::Look::card, {}, c.ground()));
        const int16_t title_h = int16_t(m.title_lines * style::line_h(style::font_title));
        const Rect16 block = layout::centered(card, card.Width(), int16_t(title_h + style::gap + assistant_steps(c, 0, 0, m.info, false)));
        const Rect16 text = layout::before(layout::after(block, layout::text_indent, 0), style::pad, 0);
        ui::tone_icon(c, point_i16_t { int16_t(block.Left() + style::pad + (style::icon_tile - style::icon) / 2), int16_t(block.Top() + style::line_w) }, m.tone);
        ui::paragraph(c, layout::top(text, title_h), m.title, style::font_title, m.tone == style::Tone::neutral ? style::text_strong : style::tone_text(m.tone), m.title_lines);
        assistant_steps(c, text.Left(), int16_t(text.Top() + title_h + style::gap), m.info, true);
    } else {
        centred_text(c, layout::top(style::page, int16_t(assistant_info_lines(m.pages) * lh)), m.info, style::text_strong, Align_t::LeftCenter(), style::text_soft);
        for (uint8_t i = 0; i < std::min<uint8_t>(m.tile_count, AssistantModel::cells); ++i) {
            assistant_case(c, assistant_tile(i, m.tile_count, m.pages), m.tiles[i], ui::state(m.chrome.focus, uint8_t(tag_body + i), m.tiles[i].mark != AssistantModel::Mark::none));
        }
        if (m.pages > 1) {
            static constexpr const char *turn[] = { "1/3", "2/3", "3/3" }; // le nombre de pages : static_assert de l'écran
            ui::button(c, assistant_button(m, assistant_turn),
                { .label = ui::raw(turn[std::min<size_t>(m.page, std::size(turn) - 1)]), .icon = &img::arrow_right_10x16, .look = ui::Look::raised },
                ui::state(m.chrome.focus, tag_body + AssistantModel::cells));
        }
    }
    if (m.foot.busy) {
        assistant_status(c, assistant_button(m, 0), m.foot);
    }
    for (uint8_t i = 0; i < m.foot.buttons.size(); ++i) {
        if (!m.foot.buttons[i].label.empty()) {
            ui::button(c, assistant_button(m, i), m.foot.buttons[i], ui::state(m.chrome.focus, uint8_t(tag_foot + i), m.foot.enabled & (1u << i)));
        }
    }
}

} // namespace od3d
