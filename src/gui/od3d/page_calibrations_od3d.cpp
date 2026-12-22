/// @file
#include "page_calibrations_od3d.hpp"

#include <algorithm>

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
                ui::button(c, foot_button(i), spec, ui::state(focus, uint8_t(tag_foot + i), f.enabled & (1u << i)));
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

    /// Un puits encore vide : à quoi sert la mesure
    void purpose(ui::Canvas &c, Rect16 r, const char *msgid) {
        const Rect16 room = layout::centered(r, r.Width(), std::min<int16_t>(int16_t(r.Height()), 4 * lh));
        ui::paragraph(c, room, ui::tr(msgid), style::font_body, style::text_soft, UINT8_MAX, Align_t::Center());
    }

    /// Les lignes de texte sous une valeur dans un panneau (corps r, valeur haute de used px)
    Rect16 line_under(Rect16 r, int16_t used, uint8_t i) {
        return Rect16(r.Left() + style::pad, int16_t(r.Top() + used + lh * i), uint16_t(r.Width() - 2 * style::pad), lh);
    }

} // namespace

/// Un puits : corps, plage calée à droite, titre (« ... » s'il touche la plage), puis les légendes entre le titre et la
/// plage ; sans place, une légende s'efface plutôt que d'écrire sur le titre
void well(ui::Canvas &c, Rect16 r, const ui::Text &title, const ui::Text &range, std::span<const ui::Legend> legend) {
    ui::panel(c, r, { .title = title, .note = range, .look = ui::Look::well });
    const Rect16 head = ui::panel_head(r);
    if (legend.empty() || !c.touches(head)) {
        return;
    }
    const size_t n = range.empty() ? 0 : ui::glyphs(c.frame().chars(range));
    const int16_t range_w = int16_t(n * style::char_w(style::font_body));
    // DESIGN-14 : « · » entre les légendes et la plage (8 px, moins qu'un caractère : « Y 5-150 Hz » se lisait d'un bloc)
    const int16_t dot_w = n ? int16_t(3 * style::char_w(style::font_body)) : 0;
    if (n) {
        ui::label(c, Rect16(int16_t(head.Left() + head.Width() - range_w - dot_w), head.Top(), uint16_t(dot_w), head.Height()), ui::raw("\xC2\xB7"), style::font_body,
            style::text_muted, Align_t::Center());
    }
    const int16_t title_w = title.empty() ? 0 : int16_t(ui::glyphs(c.frame().chars(title)) * style::char_w(style::font_body));
    ui::legend(c, layout::before(layout::after(head, title_w, title_w ? style::gap : 0), int16_t(range_w + dot_w), 0), legend);
}

// ---- Commun ----

ui::ButtonSpec action_button(bool busy, const char *msgid, const img::Resource *icon) {
    return busy ? ui::ButtonSpec { .label = ui::tr(N_("Cancel")), .icon = &img::cancel_16x16, .look = ui::Look::outline }
                : ui::ButtonSpec { .label = ui::tr(msgid), .icon = icon, .look = ui::Look::primary };
}

void draw_foot(ui::Canvas &c, const MeasureFoot &f, const ui::Chrome &chrome) {
    const Rect16 r = layout::note(f.lines);
    if (!f.busy) {
        ui::note(c, r, {}, f.tone, f.lines); // l'icône
        const bool toned = f.tone != style::Tone::neutral;
        const std::optional<Color> soft = toned ? std::optional<Color>(style::text_soft) : std::nullopt;
        const Rect16 words(int16_t(r.Left() + 2 * style::pad + style::icon_tile), r.Top(), uint16_t(note_chars * style::char_w(style::font_body)), r.Height());
        ui::paragraph(c, words, f.note, style::font_body,
            toned ? style::tone_text(f.tone) : style::text_soft, f.lines, Align_t::LeftTop(), soft);
    } else {
        ui::progress_note(c, r, f.note, f.percent, chrome.spin, std::max<uint8_t>(f.lines, 2));
    }
    foot_buttons(c, f, chrome.focus);
}

// ---- Réponse du ventilateur ----

void draw_fan(ui::Canvas &c, const FanModel &m) {
    c.background(ui::Ground::page);
    const Rect16 values = fan_values();
    // DESIGN-13 : les deux cartes ont les mêmes lignes (étiquette, grande valeur, ligne du dessous), alignées ; le régime à
    // 100 % est celui de la montée mesurée, sous elle
    ui::value(c, layout::column(values, 2, 0), { .label = ui::tr(N_("Rise time")), .value = m.rise, .sub = m.rpm, .big = true }, {});
    ui::value(c, layout::column(values, 2, 1), { .label = ui::tr(N_("Fan lead")), .value = m.lead, .sub = ui::raw(""), .big = true }, {});
    const ui::Legend threshold[] = { { style::warning, ui::tr(N_("90% reached")) } };
    well(c, fan_well(), ui::tr(N_("Print fan speed")), m.range, threshold);
    if (!m.curve) {
        purpose(c, fan_curve(), N_("Starts the fan in time for bridges."));
    }
    draw_foot(c, m.foot, m.chrome);
}

// ---- Amortissement ----

void draw_damping(ui::Canvas &c, const DampingModel &m) {
    c.background(ui::Ground::page);
    const Rect16 values = damping_values();
    for (uint8_t i = 0; i < m.axes.size(); ++i) {
        ui::ValueSpec axis = m.axes[i];
        axis.mark = i ? style::curve_green : style::curve_blue; // la couleur de sa courbe (DESIGN-2 : fixe, jamais l'accent)
        ui::value(c, layout::column(values, 2, i), axis, ui::State { .disabled = !m.measured[i] });
    }
    const ui::Legend legend[] = { { style::curve_blue, ui::raw("X") }, { style::curve_green, ui::raw("Y") } };
    well(c, damping_well(), ui::tr(N_("Vibrations")), m.range, legend);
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
        const int16_t used = ui::value_lines(c, left, m.slope, s);
        ui::label(c, line_under(left, used, 0), m.at_250, style::font_body, style::text);
        ui::label(c, line_under(left, used, 1), m.spread, style::font_body, style::text_muted);
    }
    if (!m.curve) {
        ui::panel(c, expansion_well(), { .look = ui::Look::well });
        purpose(c, layout::inset(expansion_well(), style::pad), N_("Keeps the first layer at the right height when the nozzle is hot."));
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
    const Rect16 chart = low_chart_area(e_jump_well());
    bars(c, chart, std::span(m.bars.data(), std::min<size_t>(m.bar_count, m.bars.size())), style::secondary);
    if (m.stepped) {
        const ui::Legend states[] = { { style::ok, ui::tr(N_("passes")) }, { style::danger, ui::tr(N_("stalls")) }, { style::text_strong, ui::tr(N_("kept")) } }; // « gardé » en blanc : l'accent se confondait avec le rouge
        ui::legend(c, second_head(e_jump_well()), std::span(states).first(m.saved >= 0 ? 3 : 2));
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
    for (uint8_t a = 0; a < m.axes.size(); ++a) {
        const SpeedModel::Axis &axis = m.axes[a];
        const Rect16 r = speed_well(a);
        ui::panel(c, r, { .title = axis.title, .note = axis.note, .note_tone = axis.note_tone, .look = ui::Look::well });
        bars(c, chart_area(r), std::span(axis.bars.data(), std::min<size_t>(m.bar_count, axis.bars.size())), style::text_faint);
    }
    if (!m.curve) {
        purpose(c, chart_area(speed_well(0)), N_("Finds the speeds that make the printer vibrate."));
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
        // Le K retenu d'abord, avec son mot ; dessous les essais de part et d'autre et la vitesse demandée à l'extrudeur. Les
        // couleurs des courbes : jamais l'accent (DESIGN-2) ; éteinte : cette courbe manque
        const auto mark = [&](uint8_t i, Color color) { return ui::Legend { (m.waves & (1u << i)) ? color : style::text_faint, m.k[i] }; };
        const ui::Legend best[] = { mark(1, style::curve_green) };
        const ui::Legend others[] = { mark(0, style::curve_blue), mark(2, style::danger), { style::curve_grey, ui::tr(N_("requested")) } };
        ui::label(c, ui::panel_head(pa_well()), ui::tr(N_("Force")), style::font_body, style::text_muted);
        ui::legend(c, ui::panel_head(pa_well()), best);
        ui::legend(c, second_head(pa_well()), others);
    } else {
        purpose(c, layout::inset(pa_well(), style::pad), N_("For clean corners: the filament stops and starts at the right moment."));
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

namespace {
    void assistant_mark(ui::Canvas &c, Rect16 r, AssistantModel::Mark mark, ui::State st) {
        using Mark = AssistantModel::Mark;
        static_assert(uint8_t(Mark::running) == uint8_t(ui::StepSpec::Mark::current) && uint8_t(Mark::skipped) == uint8_t(ui::StepSpec::Mark::skipped));
        if (mark == Mark::failed) { // une icône, pas le disque de ui::steps : la couleur seule le distinguait de « en cours »
            ui::tone_icon(c, r.TopLeft(), style::Tone::danger);
        } else if (mark == Mark::manual) {
            ui::accessory(c, point_i16_t { int16_t(r.Left() + r.Width() - ui::accessory_w(ui::Accessory::chevron)), int16_t(r.Top() + r.Height() / 2) }, ui::Accessory::chevron, st);
        } else if (mark != Mark::none) {
            const ui::StepSpec spec { .mark = ui::StepSpec::Mark(mark) };
            ui::steps(c, r, std::span(&spec, 1));
        }
    }

    /// Les étapes d'une consigne depuis y : une phrase par étape, un peu d'air entre deux (rien entre les lignes d'une même
    /// phrase) ; rend leur hauteur, sans rien peindre si paint est faux
    int16_t assistant_steps(ui::Canvas &c, int16_t x, int16_t y, const ui::Text &t, bool paint) {
        const std::span<const char> s = c.frame().chars(t);
        const std::string_view all(s.data(), s.size());
        int16_t h = 0;
        for (size_t at = 0; at < all.size();) {
            const text::Line l = text::next_line(all, at, note_chars);
            if (paint) {
                c.text(Rect16(x, int16_t(y + h), uint16_t(note_chars * style::char_w(style::font_body)), lh), s.subspan(l.begin, l.end - l.begin), style::font_body, style::text, Align_t::LeftCenter());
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
        const Rect16 inner(int16_t(r.Left() + style::pad_s), r.Top(), uint16_t(r.Width() - 2 * style::pad_s), r.Height());
        assistant_mark(c, layout::centered(layout::right(inner, style::icon), style::icon, style::icon), t.mark, st);
        const bool two = assistant_two_lines(r) && !t.sub.empty();
        const Rect16 text = layout::centered(layout::before(inner, style::icon, style::gap_s), int16_t(assistant_name_chars * style::char_w(style::font_body)), int16_t(two ? 2 * lh : lh));
        ui::label(c, layout::top(text, lh), t.name, style::font_body, skin.fg);
        if (two) {
            ui::label(c, layout::bottom(text, lh), t.sub, style::font_body, t.checked && !st.disabled ? style::text_soft : skin.fg_soft);
        }
    }
} // namespace

void draw_assistant(ui::Canvas &c, const AssistantModel &m) {
    c.background(ui::Ground::page);
    if (m.wide) {
        // La consigne au milieu de sa carte : le geste en gras, puis ses étapes, une par ligne
        const Rect16 card = layout::body(0);
        ui::body(c, card, ui::skin(ui::Look::card, {}, c.ground()));
        const int16_t title_h = int16_t(m.title_lines * style::line_h(style::font_title));
        const Rect16 block = layout::centered(card, card.Width(), int16_t(title_h + style::gap + assistant_steps(c, 0, 0, m.info, false)));
        const int16_t indent = int16_t(2 * style::pad + style::icon_tile);
        const Rect16 text(int16_t(block.Left() + indent), block.Top(), uint16_t(block.Width() - indent - style::pad), block.Height());
        ui::tone_icon(c, point_i16_t { int16_t(block.Left() + style::pad + (style::icon_tile - style::icon) / 2), int16_t(block.Top() + style::line_w) }, m.tone);
        ui::paragraph(c, layout::top(text, title_h), m.title, style::font_title, m.tone == style::Tone::neutral ? style::text_strong : style::tone_text(m.tone), m.title_lines);
        assistant_steps(c, text.Left(), int16_t(text.Top() + title_h + style::gap), m.info, true);
    } else {
        // Toute la largeur : 51 caractères par ligne
        ui::paragraph(c, layout::top(style::page, int16_t(m.info_lines * lh)), m.info, style::font_body, style::text_strong, m.info_lines, Align_t::LeftCenter(), style::text_soft);
        if (m.pages > 1) {
            static constexpr const char *turn[] = { "1/3", "2/3", "3/3" }; // le nombre de pages : static_assert de l'écran
            ui::button(c, assistant_tile(assistant_turn, m.info_lines, m.rows),
                { .label = ui::raw(turn[std::min<size_t>(m.page, std::size(turn) - 1)]), .icon = m.page + 1 == m.pages ? &img::arrow_left_16x16 : &img::arrow_right_10x16, .look = ui::Look::raised },
                ui::state(m.chrome.focus, tag_body + assistant_turn));
        }
        for (uint8_t i = 0; i < std::min<uint8_t>(m.tile_count, AssistantModel::cells); ++i) {
            assistant_case(c, assistant_tile(i, m.info_lines, m.rows), m.tiles[i], ui::state(m.chrome.focus, uint8_t(tag_body + i), m.tiles[i].mark != AssistantModel::Mark::none));
        }
    }
    foot_buttons(c, m.foot, m.chrome.focus);
}

} // namespace od3d
