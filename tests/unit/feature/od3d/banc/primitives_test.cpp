/// @file
/// OneDrop3D : le moteur par bandes (canvas_od3d.hpp) : ses primitives point par point, leur planche (deux fonds, trois
/// thèmes) et une page d'essai minimale, vérifiées par le banc d'images (banc.hpp).
#include "banc.hpp"

#include <gui/od3d/layout_od3d.hpp>
#include <gui/od3d/spool_draw.hpp>
#include <img_resources.hpp>

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <cstring>

using namespace od3d;

namespace {

/// Une bande de w × h à la main, remplie de back, et son Canvas (clip : toute la bande, sauf clip donné)
struct Band {
    Rect16 rect;
    std::vector<uint8_t> px;
    ui::Frame frame { 0 };
    ui::Canvas canvas;

    Band(Rect16 r, Color back, std::optional<Rect16> clip = std::nullopt)
        : rect(r)
        , px(size_t(r.Width()) * r.Height() * 3)
        , canvas(r, px.data(), clip.value_or(r), frame) {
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

int channel_gap(Color a, Color b) {
    return std::max({ std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b) });
}

} // namespace

TEST_CASE("od3d canvas: a fill cut by the clip writes nothing outside") {
    const Color back = Color::from_raw(0x102030), ink = Color::from_raw(0xF0E0D0);
    const Rect16 clip(20, 3, 30, 2);
    Band b(Rect16(0, 0, 80, 8), back, clip);
    b.canvas.fill(Rect16(10, 0, 60, 8), ink);
    b.canvas.round(Rect16(0, 0, 80, 8), 4, ink);
    b.canvas.text(Rect16(0, 0, 80, 8), ui::raw("Essai"), style::font_body, ink);
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 80; ++x) {
            INFO("(" << x << ", " << y << ")");
            CHECK(b.at(x, y) == (clip.Contain(point_i16_t { int16_t(x), int16_t(y) }) ? ink : back));
        }
    }
}

TEST_CASE("od3d canvas: rounded corners match display::draw_rounded_rect within a level") {
    const Color back = Color::from_raw(0x1B1C1E), body = Color::from_raw(0xF8651B);
    for (const uint8_t r : { style::radius_small, style::radius, uint8_t(13) }) {
        const Rect16 rect(0, 0, 60, 40);
        Band b(rect, back);
        b.canvas.round(rect, r, body);
        for (int y = 0; y < r; ++y) {
            for (int x = 0; x < r; ++x) {
                // Les points de draw_rounded_rect (display_ex.cpp) : le mélange en quarts de spool::mix_quarters
                const Color want = spool::mix_quarters(body, back, spool::corner_beyond_quarters(x, y, r));
                INFO("rayon " << int(r) << " (" << x << ", " << y << ")");
                CHECK(channel_gap(b.at(x, y), want) <= (std::abs(body.r - back.r) + 3) / 4);
                CHECK(b.at(59 - x, 39 - y) == b.at(x, y)); // les 4 coins pareils
                CHECK(b.at(59 - x, y) == b.at(x, y));
            }
        }
        CHECK(b.at(r, r) == body);
        CHECK(b.at(30, 0) == body);
        CHECK(b.at(0, 0) == back);
    }
}

TEST_CASE("od3d canvas: letters blend in 16 levels, inside their measured width") {
    const Color back = Color::from_raw(0x26282B), fg = Color::from_raw(0xF2F2F2);
    for (const style::FontRole role : { style::font_body, style::font_title, style::font_value, style::font_hero }) {
        for (const char ch : { '0', '%', 'j', 'W', 'g' }) {
            const char s[2] = { ch, 0 };
            const int w = text::width(s, role);
            const Rect16 rect(0, 0, uint16_t(w + 8), style::line_h(role));
            Band levels(rect, COLOR_BLACK), b(rect, back); // sur du noir en blanc : la couverture de chaque point
            levels.canvas.text(rect, ui::raw(s), role, COLOR_WHITE, Align_t::LeftTop());
            b.canvas.text(rect, ui::raw(s), role, fg, Align_t::LeftTop());
            int inked = 0;
            for (int y = 0; y < rect.Height(); ++y) {
                for (int x = 0; x < rect.Width(); ++x) {
                    const int l = levels.at(x, y).r / 17;
                    inked += l > 0;
                    const auto of = [&](int c0, int c1) { return uint8_t(((15 - l) * c0 + l * c1) / 15); };
                    INFO("'" << ch << "' (" << x << ", " << y << ") niveau " << l);
                    CHECK(b.at(x, y) == Color::from_rgb(of(back.r, fg.r), of(back.g, fg.g), of(back.b, fg.b)));
                    CHECK((l == 0 || x < w));
                }
            }
            CHECK(inked > 10);
        }
    }
}

TEST_CASE("od3d canvas: the glass fill is the theme's glass") {
    // round(corps, rayon, surface, 150) sur l'illustration : le calcul de theme::under(glass, …), sans couleur clé
    banc::use_theme(theme::Id::legend);
    REQUIRE(theme::active());
    const Rect16 rect(100, 150, 40, 2);
    Band b(rect, Color::from_raw(0));
    b.canvas.background(ui::Ground::illustration);
    b.canvas.fill(rect, style::surface, theme::glass_weight);
    for (int x = rect.Left(); x <= rect.Right(); ++x) {
        CHECK(b.at(x, 150) == theme::under(style::glass, x, 150));
    }
    // Une couleur clé passée au Canvas montre ce qu'elle montre
    b.canvas.fill(rect, style::glass);
    for (int x = rect.Left(); x <= rect.Right(); ++x) {
        CHECK(b.at(x, 151) == theme::under(style::glass, x, 151));
    }
    theme::release();
    banc::use_theme(theme::Id::classic);
}

TEST_CASE("od3d canvas: a full Frame draws the same points") {
    // Plus de textes et d'icônes que le Frame n'en garde (48 entrées) : les suivants sont relus à chaque bande
    static const char *const words[] = { "Réglages", "Imprimer", "Atelier", "Accueil", "Température", "Vitesse", "Bobine", "Écran" };
    static const img::Resource *const icons[] = { &img::home_shape_16x16, &img::spool_16x16, &img::settings_16x16, &img::ok_color_16x16,
        &img::nok_color_16x16, &img::wifi_16x16, &img::fan_16x16, &img::nozzle_16x16 };
    const banc::Draw draw = [](ui::Canvas &c) {
        c.background(ui::Ground::page);
        for (int i = 0; i < 64; ++i) {
            const Rect16 r = layout::cell(style::page, 4, 16, uint8_t(i), 2);
            c.icon(point_i16_t { r.Left(), r.Top() }, *icons[i % 8], ui::IconLook(i % 3));
            c.text(layout::after(r, style::icon, 2), ui::tr(words[i % 8]), style::font_body, style::text); // même msgid : une entrée
            static char buf[64][12];
            snprintf(buf[i], sizeof buf[i], "%d", i);
            c.text(r, ui::of(string_view_utf8::MakeRAM(buf[i])), style::font_body, style::text_muted, Align_t::RightCenter()); // 64 vues
        }
    };
    banc::Image a, b;
    banc::render(a, style::screen_rect, [](ui::Canvas &c, const void *d) { (*static_cast<const banc::Draw *>(d))(c); }, &draw);
    banc::render(b, style::screen_rect, [](ui::Canvas &c, const void *d) { (*static_cast<const banc::Draw *>(d))(c); }, &draw, { .heap_full = true });
    CHECK(a == b);
    // Un Frame petit : la table se remplit avant la fin
    ui::Frame small(3000);
    CHECK(small.size() == 3000);
    for (int i = 0; i < 60; ++i) {
        static char texts[60][8];
        snprintf(texts[i], sizeof texts[i], "t%d", i);
        CHECK(small.chars(ui::of(string_view_utf8::MakeRAM(texts[i]))).size() == strlen(texts[i]));
    }
}

TEST_CASE("od3d canvas: layout and text helpers") {
    CHECK(ui::width(std::span<const char>("Réglages\nsuite", 15)) == text::width("Réglages"));
    CHECK(ui::width({}) == 0);
    CHECK(ui::tr("Files").kind() == ui::Text::Kind::msgid);
    CHECK(ui::raw("47 %").kind() == ui::Text::Kind::ram);
    CHECK(ui::Text {}.empty());
}

// ---- Planche des primitives, sur les deux fonds, dans les trois thèmes ----

TEST_CASE("od3d banc: primitives") {
    banc::Planche p("primitives");
    p.cell("aplats", 120, 40, [](ui::Canvas &c, Rect16 r) {
        c.fill(layout::column(r, 3, 0, 4), style::surface);
        c.fill(layout::column(r, 3, 1, 4), style::secondary);
        c.fill(layout::column(r, 3, 2, 4), style::accent);
    });
    p.cell("verre 150", 120, 40, [](ui::Canvas &c, Rect16 r) { c.round(r, style::radius, style::surface, 150); });
    p.cell("arrondis 8, 12, pastille", 190, 40, [](ui::Canvas &c, Rect16 r) {
        c.round(layout::share(r, { 2, 3, 4 }, 0, 6), style::radius_small, style::surface);
        c.round(layout::share(r, { 2, 3, 4 }, 1, 6), style::radius, style::secondary);
        const Rect16 pill = layout::centered(layout::share(r, { 2, 3, 4 }, 2, 6), 80, style::h_chrome);
        c.round(pill, style::pill(pill.Height()), style::accent);
    });
    p.cell("coins du haut seuls", 120, 40, [](ui::Canvas &c, Rect16 r) { c.round(r, style::radius, style::surface, 255, MIC_TOP_LEFT | MIC_TOP_RIGHT); });
    p.cell("contours 1 et 2 px", 190, 40, [](ui::Canvas &c, Rect16 r) {
        c.border(layout::column(r, 2, 0), style::radius, style::line, style::line_w);
        c.border(layout::column(r, 2, 1), style::radius, style::accent, style::border_w);
    });
    p.cell("carte et contour d'attention", 150, 48, [](ui::Canvas &c, Rect16 r) {
        c.round(r, style::radius, style::surface, c.ground() == ui::Ground::illustration ? theme::glass_weight : 255);
        c.border(r, style::radius, style::warning, style::border_w);
        c.text(layout::inset(r, style::pad), ui::raw("Bientôt vide"), style::font_body, style::warning);
    });
    p.cell("polices (corps, titre, valeur)", 300, 76, [](ui::Canvas &c, Rect16 r) {
        c.round(r, style::radius, style::surface);
        c.text(layout::text_line(r, 0, style::font_body, style::pad_s), ui::raw("Réglages : é è à ç ô ü ł č ß"), style::font_body, style::text);
        c.text(Rect16(r.Left() + style::pad_s, r.Top() + style::pad_s + 17, r.Width() - 2 * style::pad_s, style::line_h(style::font_title)), ui::raw("Température"), style::font_title, style::text_strong);
        c.text(Rect16(r.Left() + style::pad_s, r.Top() + style::pad_s + 38, r.Width() - 2 * style::pad_s, 22), ui::raw("215 °C"), style::font_value, style::accent);
    });
    p.cell("grande", 150, 60, [](ui::Canvas &c, Rect16 r) {
        c.round(r, style::radius, style::surface);
        c.text(r, ui::raw("47 %"), style::font_hero, style::text_strong, Align_t::Center());
    });
    static const img::Resource *const icons[] = { &img::home_shape_16x16, &img::spool_16x16, &img::settings_16x16, &img::print_16x16,
        &img::temperature_16x16, &img::fan_16x16, &img::wifi_16x16, &img::move_16x16, &img::ok_color_16x16, &img::nok_color_16x16,
        &img::warning_16x16, &img::openprinttag_orange_16x16 };
    for (const ui::IconLook look : { ui::IconLook::plain, ui::IconLook::black, ui::IconLook::dimmed }) {
        static const char *const names[] = { "12 icônes, telles quelles", "12 icônes, noires (sur l'accent)", "12 icônes, atténuées" };
        p.cell(names[int(look)], 12 * 24 + 8, 32, [look](ui::Canvas &c, Rect16 r) {
            c.round(r, style::radius_small, look == ui::IconLook::black ? style::accent : style::surface);
            for (int i = 0; i < 12; ++i) {
                c.icon(point_i16_t { int16_t(r.Left() + 8 + 24 * i), int16_t(r.Top() + 8) }, *icons[i], look);
            }
        });
    }
    p.cell("icône 48 px", 56, 56, [](ui::Canvas &c, Rect16 r) { c.icon(point_i16_t { int16_t(r.Left() + 4), int16_t(r.Top() + 4) }, img::warning_48x48); });
    p.cell("bobines de 12 à 104", 330, 108, [](ui::Canvas &c, Rect16 r) {
        static constexpr uint8_t sizes[] = { style::spool_xs, style::spool_s, style::spool_m, style::spool_l, style::spool_xl, style::spool_xxl, style::spool_hero };
        int x = r.Left() + 2;
        for (size_t i = 0; i < std::size(sizes); ++i) {
            const uint8_t d = sizes[i];
            const spool::Look look { i == 3 ? std::nullopt : std::optional<Color>(i % 2 ? Color::from_raw(0x2E9E5B) : Color::from_raw(0xD8462F)), uint8_t(100 - 12 * i) };
            c.spool(point_i16_t { int16_t(x), int16_t(r.Top() + (r.Height() - d) / 2) }, look, d, i == 4 ? std::optional<Color>(style::accent) : std::nullopt);
            x += d + 6;
        }
    });
    p.cell("anneaux", 120, 40, [](ui::Canvas &c, Rect16 r) {
        c.ring(layout::column(r, 3, 0), 3, style::line, style::accent, 0, 90);
        c.ring(layout::column(r, 3, 1), 3, style::line, style::accent, 0, 250);
        c.ring(layout::column(r, 3, 2), 4, style::line, style::ok, 0, 360);
    });
    p.cell("points calculés", 120, 40, [](ui::Canvas &c, Rect16 r) {
        c.pixels(r, [](const void *, int x, int y, Color under) { return (x / 4 + y / 4) % 2 ? under : style::curve_blue; }, nullptr);
    });
}

// ---- Page d'essai minimale : fond, 3 cartes, textes ----

namespace {

struct EssaiModel {
    const char *title;
    const char *values[3];
    ui::Ground ground;
};

void draw_essai(ui::Canvas &c, const EssaiModel &m) {
    c.background(m.ground);
    const bool glass = c.ground() == ui::Ground::illustration;
    c.text(layout::top(style::page, style::line_h(style::font_title)), ui::raw(m.title), style::font_title, style::text_strong);
    const Rect16 cards = layout::below(style::page, style::line_h(style::font_title));
    static constexpr const img::Resource *icons[] = { &img::temperature_16x16, &img::spool_16x16, &img::fan_16x16 };
    static constexpr const char *labels[] = { "Buse", "Bobine", "Ventilateur" };
    for (uint8_t i = 0; i < 3; ++i) {
        const Rect16 r = layout::top(layout::column(cards, 3, i), style::h_tile + style::h_button);
        if (!c.touches(r)) {
            continue;
        }
        c.round(r, style::radius_for(r.Height()), style::surface, glass ? theme::glass_weight : 255);
        c.icon(point_i16_t { int16_t(r.Left() + style::pad), int16_t(r.Top() + style::pad) }, *icons[i]);
        c.text(layout::after(layout::text_line(r, 0), style::icon), ui::raw(labels[i]), style::font_body, style::text_muted);
        c.text(layout::text_line(r, 1, style::font_value), ui::raw(m.values[i]), style::font_value, style::text_strong);
    }
    const Rect16 button = layout::footer_button(2);
    c.round(button, style::radius_for(button.Height()), style::accent);
    c.text(button, ui::raw("Valider"), style::font_title, style::on_accent, Align_t::Center());
    const Rect16 cancel = layout::footer_button(0);
    c.border(cancel, style::radius_for(cancel.Height()), style::line, style::line_w);
    c.text(cancel, ui::raw("Annuler"), style::font_body, style::text_soft, Align_t::Center());
}

} // namespace

TEST_CASE("od3d banc: test page") {
    banc::page("essai", draw_essai, EssaiModel { "Page d'essai", { "215 °C", "PETG 74 %", "100 %" }, ui::Ground::page });
    banc::page("essai-accueil", draw_essai, EssaiModel { "Accueil illustré", { "215 °C", "PETG 74 %", "100 %" }, ui::Ground::illustration });
}

// ---- Trous : une fenêtre directe prête (vignette gardée), P1.1 de socle-2 ----

namespace {

/// Ce que reçoit l'écran, dans l'ordre : un rectangle envoyé (hole < 0) ou le tour d'un trou (hole = i)
struct Sent {
    Rect16 rect;
    int hole = -1;
};
std::vector<Sent> sent;
banc::Image *hole_target = nullptr;

/// Comme ili9488_draw_bands, et chaque envoi enregistré
void recording_sink(Rect16 rect, ui::BandFill fill, const void *ctx) {
    sent.push_back({ rect });
    std::vector<uint8_t> band(size_t(rect.Width()) * 3);
    for (int y = rect.Top(); y <= rect.Bottom(); ++y) {
        fill(ctx, band.data(), Rect16(rect.Left(), int16_t(y), rect.Width(), 1));
        std::copy_n(band.data(), band.size(), hole_target->px.data() + (size_t(y) * hole_target->w + rect.Left()) * 3);
    }
}

} // namespace

TEST_CASE("od3d canvas: a ready direct window's hole gets nothing before its image") {
    banc::use_theme(theme::Id::legend);
    const EssaiModel model { "Trous", { "215 °C", "PETG 74 %", "100 %" }, ui::Ground::illustration };
    const ui::Paint paint = [](ui::Canvas &c, const void *m) { draw_essai(c, *static_cast<const EssaiModel *>(m)); };
    banc::Image whole, holed;
    banc::render(whole, style::screen_rect, paint, &model);

    const Rect16 rect(0, 41, 480, 234);
    // Deux vignettes sur une même rangée, une plus bas, une décalée qui commence au milieu d'elle, une hors du rectangle
    const std::array<Rect16, 5> holes { Rect16(200, 60, 104, 57), Rect16(20, 60, 104, 57), Rect16(20, 150, 187, 103), Rect16(300, 200, 104, 57), Rect16(0, 290, 50, 20) };
    hole_target = &holed;
    sent.clear();
    ui::render(rect, paint, &model, recording_sink, ui::Holes { holes, [](void *, size_t i) { sent.push_back({ Rect16(), int(i) }); }, nullptr });
    theme::release();
    hole_target = nullptr;

    // Chaque trou dans le rectangle : une fois, et rien n'est envoyé dessous
    std::array<int, holes.size()> turns {};
    for (const Sent &s : sent) {
        if (s.hole >= 0) {
            ++turns[s.hole];
            continue;
        }
        CHECK(rect.Contain(s.rect));
        for (const Rect16 &h : holes) {
            CHECK_FALSE(s.rect.HasIntersection(h));
        }
    }
    CHECK(turns == std::array<int, holes.size()> { 1, 1, 1, 1, 0 });

    // Le reste du rectangle : chaque point envoyé une fois, avec les points du dessin complet
    std::vector<uint8_t> times(size_t(style::screen_w) * style::screen_h);
    for (const Sent &s : sent) {
        for (int y = s.rect.Top(); s.hole < 0 && y <= s.rect.Bottom(); ++y) {
            for (int x = s.rect.Left(); x <= s.rect.Right(); ++x) {
                ++times[size_t(y) * style::screen_w + x];
            }
        }
    }
    int wrong = 0, missing = 0;
    for (int y = rect.Top(); y <= rect.Bottom(); ++y) {
        for (int x = rect.Left(); x <= rect.Right(); ++x) {
            const point_i16_t p { int16_t(x), int16_t(y) };
            const bool in_hole = std::any_of(holes.begin(), holes.end(), [&](const Rect16 &h) { return h.Contain(p); });
            const uint8_t n = times[size_t(y) * style::screen_w + x];
            missing += !in_hole && n != 1;
            wrong += !in_hole && !(holed.at(x, y) == whole.at(x, y));
        }
    }
    CHECK(missing == 0);
    CHECK(wrong == 0);

    // De haut en bas : un trou vient juste après ce qui est au-dessus de sa première ligne et à sa gauche sur elle
    for (size_t k = 0; k < sent.size(); ++k) {
        if (sent[k].hole < 0) {
            continue;
        }
        const Rect16 h = holes[sent[k].hole].Intersection(rect);
        for (size_t j = 0; j < sent.size(); ++j) {
            const Rect16 r = sent[j].rect;
            if (sent[j].hole >= 0) {
                continue;
            }
            const bool before = r.Bottom() < h.Top() || (r.Top() == h.Top() && r.Right() < h.Left());
            INFO("trou " << sent[k].hole << ", envoi " << j);
            CHECK(before == (j < k));
        }
    }
    // Les envois descendent
    for (size_t k = 1; k < sent.size(); ++k) {
        if (sent[k].hole < 0 && sent[k - 1].hole < 0) {
            CHECK(sent[k].rect.Top() >= sent[k - 1].rect.Top());
        }
    }

    // Sans trou : un seul envoi, tout le rectangle
    sent.clear();
    hole_target = &holed;
    ui::render(rect, paint, &model, recording_sink, ui::Holes {});
    theme::release();
    hole_target = nullptr;
    REQUIRE(sent.size() == 1);
    CHECK(sent[0].rect == rect);
}

// ---- for_each_gap sans tableaux (pile, P2 de socle-2) : les mêmes morceaux, dans le même ordre, que l'ancien ----

namespace {

/// L'algorithme d'avant (bords triés, intervalles triés), gardé ici comme référence
template <class Fill>
void gaps_before(Rect16 area, std::span<const Rect16> rects, Fill &&fill) {
    std::vector<int16_t> edges { area.Top(), int16_t(area.Bottom() + 1) };
    for (const Rect16 &r : rects) {
        edges.push_back(std::clamp<int16_t>(r.Top(), area.Top(), area.Bottom() + 1));
        edges.push_back(std::clamp<int16_t>(r.Bottom() + 1, area.Top(), area.Bottom() + 1));
    }
    std::sort(edges.begin(), edges.end());
    for (size_t e = 0; e + 1 < edges.size(); ++e) {
        const int16_t y0 = edges[e], y1 = edges[e + 1];
        if (y0 == y1) {
            continue;
        }
        std::vector<std::pair<int16_t, int16_t>> spans;
        for (const Rect16 &r : rects) {
            if (!r.IsEmpty() && r.Top() <= y0 && r.Bottom() >= y1 - 1) {
                spans.push_back({ r.Left(), int16_t(r.Right() + 1) });
            }
        }
        std::sort(spans.begin(), spans.end());
        int16_t x = area.Left();
        const int16_t right = area.Right() + 1;
        for (const auto &s : spans) {
            if (const int16_t end = std::min(s.first, right); end > x) {
                fill(Rect16(x, y0, end - x, y1 - y0));
            }
            x = std::max(x, s.second);
        }
        if (x < right) {
            fill(Rect16(x, y0, right - x, y1 - y0));
        }
    }
}

} // namespace

TEST_CASE("od3d style: for_each_gap gives the pieces of the sorted version, in the same order") {
    uint32_t seed = 12345;
    const auto rnd = [&](int n) {
        seed = seed * 1103515245u + 12345u;
        return int((seed >> 16) % uint32_t(n));
    };
    for (int round = 0; round < 500; ++round) {
        const Rect16 area(int16_t(rnd(40)), int16_t(rnd(40)), uint16_t(1 + rnd(480)), uint16_t(1 + rnd(320)));
        std::vector<Rect16> rects(size_t(rnd(style::max_gap_rects + 2)));
        for (Rect16 &r : rects) {
            r = rnd(10) == 0 ? Rect16() : Rect16(int16_t(rnd(520) - 20), int16_t(rnd(360) - 20), uint16_t(rnd(200)), uint16_t(rnd(120)));
        }
        std::vector<Rect16> a, b;
        style::for_each_gap(area, rects, [&](Rect16 r) { a.push_back(r); });
        if (rects.size() > style::max_gap_rects) {
            b.push_back(area);
        } else {
            gaps_before(area, rects, [&](Rect16 r) { b.push_back(r); });
        }
        INFO("tour " << round);
        REQUIRE(a == b);
    }
}

TEST_CASE("od3d banc: line (chevrons, curve)") {
    banc::Planche p("trait");
    p.cell("chevrons 13 x 7, trait de 2", 120, 40, [](ui::Canvas &c, Rect16 r) {
        const int cy = r.Top() + r.Height() / 2;
        for (int k = 0; k < 4; ++k) {
            const int x = r.Left() + 16 + 28 * k;
            const int s = k % 2 ? 1 : -1; // pointe en haut, puis en bas
            c.line(point_i16_t { int16_t(x - 6), int16_t(cy - 3 * s) }, point_i16_t { int16_t(x), int16_t(cy + 3 * s) }, 2, style::text);
            c.line(point_i16_t { int16_t(x), int16_t(cy + 3 * s) }, point_i16_t { int16_t(x + 6), int16_t(cy - 3 * s) }, 2, style::text);
        }
    });
    p.cell("courbe de 2 px, cible de 1", 190, 60, [](ui::Canvas &c, Rect16 r) {
        c.round(r, style::radius_small, style::thumb_back);
        const int base = r.Top() + r.Height() - 8;
        c.line(point_i16_t { int16_t(r.Left() + 6), int16_t(r.Top() + 20) }, point_i16_t { int16_t(r.Left() + r.Width() - 7), int16_t(r.Top() + 20) }, 1, style::target);
        point_i16_t prev { int16_t(r.Left() + 6), int16_t(base) };
        for (int i = 1; i <= 12; ++i) {
            const int16_t x = int16_t(r.Left() + 6 + i * (r.Width() - 13) / 12);
            const int16_t y = int16_t(base - (i < 6 ? i * 6 : 30 + (i % 2) * 2));
            c.line(prev, point_i16_t { x, y }, 2, style::curve_blue);
            prev = { x, y };
        }
    });
}
