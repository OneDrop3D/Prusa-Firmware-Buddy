/// @file
#include "page_temperatures_od3d.hpp"

#include <algorithm>

namespace od3d {

namespace {

    using M = TemperaturesModel;

    // style-debut: courbe de la dernière minute calculée point par point (trait accent de 2 px, cible en trait plein de
    // 1 px : plus de pointillés, D1)
    struct Curve {
        const int16_t *values;
        int16_t lo, hi;
        int target_y; ///< -1 : pas de cible
        Rect16 r;
        Color line, target;
    };

    Color curve_point(const void *ctx, int x, int y, Color under) {
        const Curve &k = *static_cast<const Curve *>(ctx);
        constexpr int n = M::samples;
        const int w = k.r.Width(), h = k.r.Height() - 2;
        const int lx = x - k.r.Left(), ly = y - k.r.Top();
        const auto y_of = [&](int16_t v) { return h - (v - k.lo) * h / (k.hi - k.lo); };
        const auto x_of = [&](int i) { return i * (w - 1) / (n - 1); };
        // Haut et bas de la courbe dans la colonne lx : les segments qui la couvrent (comme draw_line)
        int top = h + 2, bottom = -1;
        const int guess = lx * (n - 1) / (w - 1);
        for (int i = std::max(1, guess); i <= std::min(n - 1, guess + 2); ++i) {
            const int xa = x_of(i - 1), xb = x_of(i);
            if (lx < xa || lx > xb) {
                continue;
            }
            const int ya = y_of(k.values[i - 1]), yb = y_of(k.values[i]);
            const auto y_at = [&](int px) { return xb == xa ? yb : ya + (yb - ya) * (std::min(px, xb) - xa) / (xb - xa); };
            top = std::min({ top, y_at(lx), y_at(lx + 1) });
            bottom = std::max({ bottom, y_at(lx), y_at(lx + 1) });
        }
        if (ly >= top && ly <= bottom + 1) {
            return k.line; // 2 px d'épaisseur
        }
        return ly == k.target_y ? k.target : under;
    }

    void curve(ui::Canvas &c, Rect16 r, const M::Heater &h) {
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
        const int ch = r.Height() - 2;
        Curve k { h.history.data(), lo, hi, h.target_c > 0 ? ch - (h.target_c - lo) * ch / (hi - lo) : -1, r, style::accent, style::target };
        c.pixels(r, curve_point, &k);
    }
    // style-fin

    void heater(ui::Canvas &c, uint8_t i, const M::Heater &h, ui::State st) {
        static constexpr const img::Resource *icons[] = { &img::nozzle_16x16, &img::heatbed_16x16, &img::enclosure_16x16 };
        static constexpr const char *labels[] = { N_("Nozzle"), N_("Bed"), N_("Chamber") };
        const Rect16 r = temps::heater(i);
        if (!c.touches(r)) {
            return;
        }
        const ui::Skin s = ui::skin(ui::Look::card, st, c.ground());
        ui::body(c, r, s);
        const int16_t used = ui::value_lines(c, r, { .label = ui::tr(labels[i]), .value = ui::raw(h.value.data()), .sub = ui::raw(h.target.data()), .icon = icons[i], .big = true }, s);
        // Chauffe, refroidit : une pastille accent devant, le texte en clair (l'accent en texte n'atteint pas 4,5:1 sur
        // une carte ciblée)
        Rect16 line(int16_t(r.Left() + style::pad), int16_t(r.Top() + used), uint16_t(r.Width() - 2 * style::pad), style::line_h(style::font_body));
        const bool marked = h.state_tone != style::Tone::neutral && !h.state.empty();
        if (marked) {
            ui::dot(c, { line.Left(), int16_t(line.Top() + (line.Height() - style::dot) / 2) }, h.state_tone);
            line = layout::after(line, style::dot, style::gap_s);
        }
        ui::label(c, line, h.state, style::font_body, st.disabled ? style::text_faint : marked ? style::text
                                                                                               : style::text_muted);
        curve(c, temps::graph(i), h);
    }

} // namespace

void draw_temperatures(ui::Canvas &c, const TemperaturesModel &m) {
    c.background(ui::Ground::page);
    for (uint8_t i = 0; i < m.heaters.size(); ++i) {
        heater(c, i, m.heaters[i], ui::state(m.chrome.focus, uint8_t(M::tag_nozzle + i), m.heaters[i].enabled));
    }
    // La filtration : l'air des ventilateurs de la chambre (comme « Ventilateurs coupés » de la veille), pas l'icône de la
    // chambre chauffée juste au-dessus
    static constexpr const img::Resource *fan_icons[] = { &img::fan_16x16, &img::turbine_16x16, &img::turbine_16x16 };
    static constexpr const char *fan_labels[] = { N_("Part fan"), N_("Chamber fan"), N_("Filtration") };
    for (uint8_t i = 0; i < m.fans.size(); ++i) {
        const M::Fan &f = m.fans[i];
        const ui::State st = ui::state(m.chrome.focus, uint8_t(M::tag_fan + i), f.enabled);
        // L'interrupteur à droite de la ligne de la valeur, le libellé sur toute la largeur (« Filtration » entier) : il
        // ne touche plus l'icône
        ui::value(c, temps::fan(i), { .label = ui::tr(fan_labels[i]), .value = f.value, .icon = fan_icons[i], .accessory = f.accessory, .accessory_on_value = true }, st);
    }
    ui::button(c, temps::action(0), { .label = ui::tr(N_("Preheat...")), .icon = &img::preheat_white_16x16, .look = ui::Look::primary }, ui::state(m.chrome.focus, M::tag_preheat, m.idle));
    ui::button(c, temps::action(1), { .label = ui::tr(N_("Filaments")) }, ui::state(m.chrome.focus, M::tag_presets));
    ui::button(c, temps::action(2), { .label = ui::tr(N_("Cool down")) }, ui::state(m.chrome.focus, M::tag_cooldown, m.idle));
}

} // namespace od3d
