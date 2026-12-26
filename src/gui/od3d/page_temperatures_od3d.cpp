/// @file
#include "page_temperatures_od3d.hpp"

#include <algorithm>
#include <cstdlib>

namespace od3d {

namespace {

    using M = TemperaturesModel;

    // style-debut: courbe de la dernière minute (trait accent de 2 px, cible en trait plein de 1 px : plus de pointillés, D1)
    void curve(ui::Canvas &c, Rect16 r, const M::Heater &h, bool on) {
        if (!c.touches(r)) {
            return;
        }
        int16_t lo = *std::min_element(h.history.begin(), h.history.end());
        int16_t hi = *std::max_element(h.history.begin(), h.history.end());
        if (h.target_c > 0) {
            lo = std::min(lo, h.target_c);
            hi = std::max(hi, h.target_c);
        }
        if (lo < 0) {
            return; // pas de mesure
        }
        if (hi - lo < 10) { // au moins 10 °C de haut : une courbe stable reste plate
            const int16_t mid = (hi + lo) / 2;
            lo = mid - 5;
            hi = mid + 5;
        }
        const int left = r.Left(), top = r.Top(), w = r.Width() - 1, ch = r.Height() - 2;
        const auto y_of = [&](int16_t v) { return top + ch - (v - lo) * ch / (hi - lo); };
        if (h.target_c > 0) {
            c.fill(Rect16(r.Left(), int16_t(y_of(h.target_c)), r.Width(), style::line_w), style::target);
        }
        // Par colonne, pas par point : le calcul de chaque point prenait 40 ms par page
        const Color line = on ? style::accent : style::text_faint;
        for (int i = 1; i < M::samples; ++i) {
            const int xa = (i - 1) * w / (M::samples - 1), xb = i * w / (M::samples - 1), ya = y_of(h.history[i - 1]), yb = y_of(h.history[i]);
            for (int x = xa, from = ya; x <= xb; ++x) {
                const int to = x < xb ? ya + (yb - ya) * (x + 1 - xa) / (xb - xa) : yb;
                c.fill(Rect16(int16_t(left + x), int16_t(std::min(from, to)), 1, uint16_t(std::abs(to - from) + 2)), line);
                from = to;
            }
        }
    }
    // style-fin

    /// Haut d'une carte : l'icône et l'étiquette à pad_s du bord, la valeur dessous. Rend le bas de l'encre de la valeur
    int16_t reading(ui::Canvas &c, Rect16 r, const img::Resource &icon, const ui::Text &label, const ui::Text &value, style::FontRole font, const ui::Skin &s) {
        const Rect16 in = layout::before(layout::after(r, style::pad, 0), style::pad_s, 0);
        const Rect16 head(in.Left(), int16_t(r.Top() + style::pad_s), in.Width(), style::line_h(style::font_body)); // la queue du « g » dépasse l'icône
        c.icon(head.TopLeft(), icon, s.icon);
        ui::label(c, layout::after(head, style::icon, style::pad_s), label, style::font_body, s.fg_soft);
        const int16_t ink = int16_t(head.Top() + style::icon + style::gap_s + style::line_w);
        ui::label(c, Rect16(in.Left(), int16_t(ink - style::ink_top(font)), in.Width(), style::line_h(font)), value, font, s.fg == style::text_faint ? style::text_faint : style::text_strong);
        return int16_t(ink - style::ink_top(font) + style::ink_bottom(font));
    }

    void heater(ui::Canvas &c, uint8_t i, const M::Heater &h, ui::State st) {
        static constexpr const img::Resource *icons[] = { &img::nozzle_16x16, &img::heatbed_16x16, &img::enclosure_16x16 };
        static constexpr const char *labels[] = { N_("Nozzle"), N_("Bed"), N_("Chamber") };
        const Rect16 r = temps::heater(i);
        if (!c.touches(r)) {
            return;
        }
        const ui::Skin s = ui::skin(ui::Look::card, st, c.ground());
        ui::body(c, r, s);
        const int16_t value = reading(c, r, *icons[i], ui::tr(labels[i]), ui::raw(h.value.data()), style::font_value, s);
        // La cible et l'état, un groupe à part : à pad_s de la valeur. Chauffe, refroidit : une pastille accent devant, le texte
        // en clair (l'accent en texte n'atteint pas 4,5:1 sur une carte ciblée)
        Rect16 line(int16_t(r.Left() + style::pad), int16_t(value + style::pad_s - style::ink_top(style::font_body)), uint16_t(r.Width() - 2 * style::pad), style::line_h(style::font_body));
        ui::label(c, line, ui::raw(h.target.data()), style::font_body, st.disabled ? style::text_faint : style::text_soft);
        line = Rect16(line.Left(), int16_t(line.Top() + line.Height()), line.Width(), line.Height());
        const bool marked = h.state_tone != style::Tone::neutral && !h.state.empty();
        if (marked) {
            ui::dot(c, layout::centered(layout::left(line, style::dot), style::dot, style::dot).TopLeft(), h.state_tone);
            line = layout::after(line, style::dot, style::gap_s);
        }
        ui::label(c, line, h.state, style::font_body, st.disabled ? style::text_faint : marked ? style::text
                                                                                               : style::text_muted);
        curve(c, temps::graph(i), h, !st.disabled);
    }

    void fan(ui::Canvas &c, uint8_t i, const M::Fan &f, ui::State st) {
        // La filtration : l'air des ventilateurs de la chambre (comme « Ventilateurs coupés » de la veille), pas l'icône de la
        // chambre chauffée juste au-dessus
        static constexpr const img::Resource *icons[] = { &img::fan_16x16, &img::turbine_16x16, &img::turbine_16x16 };
        static constexpr const char *labels[] = { N_("Part fan"), N_("Chamber fan"), N_("Filtration") };
        const Rect16 r = temps::fan(i);
        if (!c.touches(r)) {
            return;
        }
        const ui::Skin s = ui::skin(ui::Look::card, st, c.ground());
        ui::body(c, r, s);
        const int16_t value = reading(c, r, *icons[i], ui::tr(labels[i]), f.value, style::font_title, s);
        // L'interrupteur à droite de la valeur, l'étiquette sur toute la largeur (« Filtration » entier)
        constexpr int16_t ink = style::ink_bottom(style::font_title) - style::ink_top(style::font_title);
        ui::accessory(c, { int16_t(r.Left() + r.Width() - style::pad - ui::accessory_w(f.accessory)), int16_t(value - ink / 2) }, f.accessory, st);
    }

} // namespace

void draw_temperatures(ui::Canvas &c, const TemperaturesModel &m) {
    c.background(ui::Ground::page);
    for (uint8_t i = 0; i < m.heaters.size(); ++i) {
        heater(c, i, m.heaters[i], ui::state(m.chrome.focus, uint8_t(M::tag_nozzle + i), m.heaters[i].enabled));
    }
    for (uint8_t i = 0; i < m.fans.size(); ++i) {
        fan(c, i, m.fans[i], ui::state(m.chrome.focus, uint8_t(M::tag_fan + i), m.fans[i].enabled));
    }
    ui::button(c, temps::action(0), { .label = ui::tr(N_("Preheat")), .icon = &img::preheat_white_16x16, .look = ui::Look::primary }, ui::state(m.chrome.focus, M::tag_preheat, m.idle));
    ui::button(c, temps::action(1), { .label = ui::tr(N_("Filaments")) }, ui::state(m.chrome.focus, M::tag_presets));
    ui::button(c, temps::action(2), { .label = ui::tr(N_("Cool down")) }, ui::state(m.chrome.focus, M::tag_cooldown, m.idle));
}

} // namespace od3d
