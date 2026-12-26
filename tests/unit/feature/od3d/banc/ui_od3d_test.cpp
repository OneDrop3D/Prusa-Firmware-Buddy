/// @file
/// OneDrop3D : les composants (ui_od3d.hpp) et les ajouts au moteur (icône teintée, Canvas::within) point par point :
/// contrastes de la peau dans chaque thème de la table, fit, state, rectangles de la feuille, du bandeau et de l'en-tête
/// (ceux de od3d::Header, au point près), image de l'impression, « ... » d'un texte trop long.
#include "banc.hpp"

#include <gui/od3d/ui_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <cmath>

using namespace od3d;

namespace {

/// Luminance relative (WCAG) telle que l'écran l'affiche (6 bits par canal), comme theme_od3d_test.cpp
double luminance(Color c) {
    const auto linear = [](int v) {
        const double x = (v & 0xFC) / 255.0;
        return x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(c.r) + 0.7152 * linear(c.g) + 0.0722 * linear(c.b);
}

double contrast(Color a, Color b) {
    double x = luminance(a), y = luminance(b);
    if (x < y) {
        std::swap(x, y);
    }
    return (x + 0.05) / (y + 0.05);
}

/// Écart de teinte (0 à 180°) ; 180 si l'une est un gris, un blanc : on ne les confond pas
int hue_gap(Color a, Color b) {
    const auto hue = [](Color c) {
        const int hi = std::max({ c.r, c.g, c.b }), d = hi - std::min({ c.r, c.g, c.b });
        return 4 * d < hi ? -1 : hi == c.r ? (60 * (c.g - c.b) / d + 360) % 360 : hi == c.g ? 120 + 60 * (c.b - c.r) / d : 240 + 60 * (c.r - c.g) / d;
    };
    const int ha = hue(a), hb = hue(b), gap = std::abs(ha - hb);
    return ha < 0 || hb < 0 ? 180 : std::min(gap, 360 - gap);
}

/// Une bande de w × h remplie de back, et son Canvas
struct Band {
    Rect16 rect;
    std::vector<uint8_t> px;
    ui::Frame frame { 0 };
    ui::Canvas canvas;

    Band(Rect16 r, Color back)
        : rect(r)
        , px(size_t(r.Width()) * r.Height() * 3)
        , canvas(r, px.data(), r, frame) {
        for (size_t i = 0; i < px.size(); i += 3) {
            px[i] = back.b;
            px[i + 1] = back.g;
            px[i + 2] = back.r;
        }
    }

    Color at(int x, int y) const {
        const uint8_t *p = px.data() + (size_t(y - rect.Top()) * rect.Width() + (x - rect.Left())) * 3;
        return Color::from_rgb(p[2], p[1], p[0]);
    }
};

} // namespace

TEST_CASE("od3d ui: every look reads at 4.5:1 in every theme (3:1 for primary)") {
    const style::Palette kept = style::palette;
    constexpr ui::Look looks[] = { ui::Look::card, ui::Look::raised, ui::Look::primary, ui::Look::outline, ui::Look::selected, ui::Look::warning, ui::Look::danger, ui::Look::well };
    for (size_t t = 0; t < size_t(theme::Id::count); ++t) {
        const theme::Theme &th = theme::get(theme::Id(t));
        style::palette = th.palette;
        for (const ui::Look look : looks) {
            for (const bool focused : { false, true }) {
                const ui::Skin s = ui::skin(look, { .focused = focused && look != ui::Look::well }, ui::Ground::page);
                const double need = look == ui::Look::primary ? 3.0 : 4.5;
                // Sans corps : le texte est sur le fond de la page, du haut et du bas du dégradé
                const Color grounds[] = { s.fill_alpha ? s.fill : th.page_top, s.fill_alpha ? s.fill : th.page_bottom };
                for (const Color g : grounds) {
                    INFO(th.palette.screen.raw << " thème " << t << " aspect " << int(look) << (focused ? " ciblé" : ""));
                    CHECK(contrast(s.fg, g) >= need);
                    CHECK(contrast(s.fg_soft, g) >= need);
                }
            }
        }
        // Les fonds d'état contre leurs textes (bandeau d'état, valeur d'un ton)
        CHECK(contrast(style::text_strong, style::warning_fill) >= 4.5);
        CHECK(contrast(style::text_strong, style::danger_fill) >= 4.5);
        CHECK(contrast(style::warning, style::warning_fill) >= 4.5);
        CHECK(contrast(style::text_danger, style::danger_fill) >= 4.5);
        CHECK(contrast(style::ok, style::ok_fill) >= 3.0);
        CHECK(contrast(style::ok, th.palette.surface) >= 4.5);
        CHECK(contrast(style::warning, th.palette.surface) >= 4.5);
        // Une alerte n'a pas l'air d'un choix ; un choix n'est jamais entouré de rouge, la couleur d'un échec
        CHECK(hue_gap(style::warning, style::accent) >= 12);
        CHECK(hue_gap(ui::skin(ui::Look::selected, {}, ui::Ground::page).border, COLOR_RED) >= 15);
        // La 2e ligne d'une ligne en réglage (accent sur choice)
        CHECK(contrast(th.palette.accent, th.palette.choice) >= 4.5);
    }
    style::palette = kept;
}

TEST_CASE("od3d ui: state, fit, label") {
    CHECK(ui::state(3, 3).focused);
    CHECK_FALSE(ui::state(3, 4).focused);
    CHECK_FALSE(ui::state(3, 3, false).focused);
    CHECK(ui::state(3, 3, false).disabled);
    CHECK_FALSE(ui::state(ui::no_focus, 0).focused);

    Band b(Rect16(0, 0, 120, 20), style::surface);
    constexpr int bold = text::width("Impression", style::font_title);
    CHECK(ui::fit(b.canvas, ui::raw("Impression"), uint16_t(bold)) == style::font_title);
    CHECK(ui::fit(b.canvas, ui::raw("Impression"), uint16_t(bold - 1)) == style::font_body);

    // Trop long : « ... » à la fin, jamais coupé net ; tient : tel quel
    const Rect16 line(0, 0, text::width("R\xC3\xA9gl..."), style::line_h(style::font_body));
    Band cut(line, style::surface), want(line, style::surface);
    ui::label(cut.canvas, cut.rect, ui::raw("Réglages du plateau"), style::font_body, style::text);
    want.canvas.text(want.rect, ui::raw("Régl..."), style::font_body, style::text);
    CHECK(cut.px == want.px);
    Band fits(Rect16(0, 0, 72, 16), style::surface), same(Rect16(0, 0, 72, 16), style::surface);
    ui::label(fits.canvas, fits.rect, ui::raw("Réglage"), style::font_body, style::text, Align_t::Center());
    same.canvas.text(same.rect, ui::raw("Réglage"), style::font_body, style::text, Align_t::Center());
    CHECK(fits.px == same.px);
}

TEST_CASE("od3d ui: header, tabs, sheet and band rectangles") {
    // od3d::Header (widgets_od3d.cpp) : heure sur 24 h, 5 caractères
    const ui::HeaderParts p = ui::header_parts(true, false, 5);
    CHECK(p.back == Rect16(8, 7, 26, 26));
    CHECK(p.title == Rect16(42, 0, 179, 40)); // au moins why::notice_w
    CHECK(p.temps == Rect16(228, 7, 176, 26));
    CHECK(p.island == Rect16(62, 7, 158, 26));
    CHECK(p.network.x == 408);
    CHECK(p.network.y == 12);
    CHECK(p.clock == Rect16(428, 0, 44, 40));
    CHECK(p.line == Rect16(0, 40, 480, 1));
    CHECK(p.status == Rect16(42, 7, 430, 26));
    const ui::HeaderParts twelve = ui::header_parts(false, false, 8);
    CHECK(twelve.back.IsEmpty());
    CHECK(twelve.title.Left() == 8);
    CHECK(twelve.temps.Left() == 228 - 28);
    CHECK(twelve.status == Rect16(8, 7, 464, 26));
    const ui::HeaderParts compact = ui::header_parts(true, true, 5);
    CHECK(compact.back.IsEmpty());
    CHECK(compact.temps.Top() == 2);
    CHECK(compact.line.Top() == 31);
    CHECK(ui::tab_rect(3) == Rect16(360, 276, 120, 44));

    CHECK(ui::sheet_rect(ui::SheetSize::small) == Rect16(0, 154, 480, 166)); // couvre le bandeau d'état de l'écran Impression
    CHECK(ui::sheet_rect(ui::SheetSize::large) == Rect16(0, 114, 480, 206));
    for (const ui::SheetSize s : { ui::SheetSize::small, ui::SheetSize::large }) {
        const Rect16 inner = ui::sheet_inner(s);
        CHECK(inner.Left() == style::pad_l);
        CHECK(inner.Right() == style::screen_w - style::pad_l - 1);
        CHECK(style::inside(inner, ui::sheet_title(s)));
        CHECK(style::inside(inner, ui::sheet_text(s)));
        CHECK(ui::sheet_text(s).Height() >= 3 * style::line_h(style::font_body));
        for (uint8_t n = 1; n <= 3; ++n) {
            for (uint8_t i = 0; i < n; ++i) {
                const Rect16 b = ui::sheet_button(s, i, n);
                CHECK(style::inside(inner, b));
                CHECK(b.Height() == style::h_button);
                CHECK(b.Top() > ui::sheet_text(s).Bottom());
            }
        }
        CHECK(ui::sheet_above(s).Bottom() == ui::sheet_rect(s).Top() + style::radius - 1);
    }
    CHECK(ui::sheet_mark(ui::SheetSize::small).Left() == style::pad_l);
    CHECK(ui::panel_head(Rect16(8, 46, 228, 88)) == Rect16(20, 52, 204, 17));
}

TEST_CASE("od3d canvas: a tinted icon takes the tint, within() keeps its clip") {
    Band b(Rect16(0, 0, 40, 16), Color::from_raw(0));
    b.canvas.icon(point_i16_t { 0, 0 }, img::ok_16x16, style::ok);
    bool seen = false;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            const Color c = b.at(x, y);
            // Sur du noir, chaque point est la teinte à un facteur près : r, g et b gardent leurs proportions
            CHECK(std::abs(int(c.r) * style::ok.g - int(c.g) * style::ok.r) <= 2 * 255);
            seen = seen || c == style::ok;
        }
    }
    CHECK(seen); // les points pleins de l'icône blanche prennent la teinte exacte

    Band w(Rect16(0, 0, 40, 10), Color::from_raw(0));
    ui::Canvas inner = w.canvas.within(Rect16(10, 2, 5, 3));
    inner.fill(Rect16(0, 0, 40, 10), style::accent);
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 40; ++x) {
            CHECK((w.at(x, y) == style::accent) == (x >= 10 && x < 15 && y >= 2 && y < 5));
        }
    }
    CHECK(inner.ground() == w.canvas.ground());
}

TEST_CASE("od3d canvas: Prusa's orange takes the theme's accent, Classic keeps every point") {
    const style::Palette kept = style::palette;
    const auto count = [](Color wanted) {
        Band b(Rect16(0, 0, 16, 16), style::surface);
        b.canvas.icon(point_i16_t { 0, 0 }, img::nozzle_16x16);
        int n = 0;
        for (int i = 0; i < 16 * 16; ++i) {
            n += b.at(i % 16, i / 16) == wanted;
        }
        return n;
    };
    const Color prusa = Color::from_raw(0xFF6633); // tel que l'icône le garde, 4 bits par canal
    style::palette = style::classic;
    const int orange = count(prusa);
    CHECK(orange > 20);
    CHECK(count(style::accent) == 0);
    style::palette = theme::get(theme::Id::ferrari).palette;
    CHECK(count(prusa) == 0);
    CHECK(count(style::accent) == orange);
    style::palette = kept;
}

TEST_CASE("od3d ui: the print image greys what is not printed yet") {
    const Color under = style::thumb_back, part = Color::from_raw(0xF28A2E);
    CHECK(ui::print_point(part, under, 60, 50) == part); // sous la hauteur atteinte : imprimé
    CHECK(ui::print_point(part, under, 50, 50) == style::accent); // le trait de l'accent, 1 px, comme PrintThumb
    CHECK(ui::print_point(under, under, 50, 50) == style::accent); // sur toute la largeur
    const Color grey = ui::print_point(part, under, 49, 50);
    CHECK(grey.r == grey.g);
    CHECK(grey.g == grey.b);
    CHECK(grey.r < part.to_grayscale());
    CHECK(ui::print_point(under, under, 10, 50) == under); // le fond (transparent) ne change pas
}
