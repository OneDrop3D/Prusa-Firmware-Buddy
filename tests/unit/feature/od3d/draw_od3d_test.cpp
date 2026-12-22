// OneDrop3D : dessin d'une passe (images calculées, fond entre les éléments, couleur du focus).
#include <gui/od3d/spool_draw.hpp>
#include <gui/od3d/style_od3d.hpp>
#include <gui/od3d/thumbnail_od3d.hpp>

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <iterator>
#include <optional>
#include <vector>

using namespace od3d;

TEST_CASE("image calculée : les pixels de la partie, ligne par ligne, en octets de l'afficheur") {
    // Image de 10 × 6 posée en (100, 50) ; partie de 3 × 2 qui commence à son pixel (4, 2)
    constexpr Rect16 rect = { 100, 50, 10, 6 };
    constexpr Rect16 part = { 104, 52, 3, 2 };
    std::array<uint8_t, 3 * 3 * 2 + 1> out {};
    out.back() = 0xAA; // rien n'est écrit après la partie
    store_pixels(out.data(), rect, part, [](const void *, int x, int y) { return Color::from_rgb(uint8_t(x), uint8_t(y), 200); }, nullptr);
    size_t i = 0;
    for (int y = 2; y < 4; ++y) {
        for (int x = 4; x < 7; ++x) {
            INFO("x " << x << " y " << y);
            CHECK(out[i++] == 200); // bleu d'abord, comme display::fill_rect
            CHECK(out[i++] == y);
            CHECK(out[i++] == x);
        }
    }
    CHECK(out.back() == 0xAA);
}

TEST_CASE("fond entre les éléments : chaque pixel peint une fois, jamais sous un élément") {
    constexpr Rect16 area = { 0, 0, 100, 50 };
    const std::array<Rect16, 5> rects { {
        { 10, 5, 20, 10 },
        { 50, 0, 30, 50 },
        { 5, 40, 10, 20 }, // dépasse en bas
        { 15, 8, 20, 4 }, // chevauche le premier
        {}, // vide
    } };
    std::array<std::array<int, 100>, 50> painted {};
    style::for_each_gap(area, rects, [&](Rect16 r) {
        for (int y = r.Top(); y <= r.Bottom(); ++y) {
            for (int x = r.Left(); x <= r.Right(); ++x) {
                REQUIRE((x >= 0 && x < 100 && y >= 0 && y < 50));
                ++painted[y][x];
            }
        }
    });
    for (int y = 0; y < 50; ++y) {
        for (int x = 0; x < 100; ++x) {
            bool covered = false;
            for (const Rect16 &r : rects) {
                covered = covered || (!r.IsEmpty() && x >= r.Left() && x <= r.Right() && y >= r.Top() && y <= r.Bottom());
            }
            INFO("x " << x << " y " << y);
            CHECK(painted[y][x] == (covered ? 0 : 1));
        }
    }
}

TEST_CASE("focus : un ton plus clair, la ligne ciblée de la maquette pour une carte") {
    CHECK(style::focused(style::surface) == Color::from_raw(0x34373C));
    CHECK(style::focused(style::accent) != style::accent);
    CHECK(style::focused(COLOR_WHITE) == COLOR_WHITE);
}

TEST_CASE("cartes : les colonnes 10 et 11 d'un coin de rayon 12 sont pleines (texte des tuiles à 10 px du bord)") {
    for (int y = 0; y < 12; ++y) {
        CHECK(spool::corner_beyond_quarters(10, y, 12) == 0);
        CHECK(spool::corner_beyond_quarters(11, y, 12) == 0);
    }
}

TEST_CASE("dessin d'une passe : de haut en bas, chaque élément avec le fond à sa hauteur, une seule fois") {
    constexpr Rect16 area = { 0, 0, 100, 60 };
    const std::array<Rect16, 5> rects { {
        { 0, 0, 100, 10 }, // en-tête
        { 10, 30, 30, 20 }, // carte du bas, inscrite avant celle du haut
        { 10, 14, 30, 12 },
        { 50, 12, 40, 40 },
        { 52, 10, 10, 10 }, // chevauche le précédent, commence plus haut : peint après lui
    } };
    std::vector<int> order; // index d'élément, ou -1 - y d'une bande du fond
    std::array<std::array<int, 100>, 60> painted {};
    style::paint_top_down(
        area, rects, [&](size_t i) { order.push_back(int(i)); },
        [&](Rect16 r) {
            // Les éléments qui commencent à cette hauteur ou au-dessus sont déjà peints
            for (size_t i = 0; i < rects.size(); ++i) {
                if (rects[i].Top() <= r.Top()) {
                    INFO("bande " << r.Top() << ", élément " << i);
                    CHECK(std::find(order.begin(), order.end(), int(i)) != order.end());
                }
            }
            for (int y = r.Top(); y <= r.Bottom(); ++y) {
                for (int x = r.Left(); x <= r.Right(); ++x) {
                    ++painted[y][x];
                }
            }
            order.push_back(-1 - r.Top());
        });

    // Chaque élément une fois ; le haut avant le bas ; un élément après celui, plus ancien, qu'il chevauche
    std::vector<int> elements;
    std::copy_if(order.begin(), order.end(), std::back_inserter(elements), [](int v) { return v >= 0; });
    CHECK(elements == std::vector<int> { 0, 3, 4, 2, 1 });
    // Fond : chaque pixel hors des éléments une fois
    for (int y = 0; y < 60; ++y) {
        for (int x = 0; x < 100; ++x) {
            bool covered = false;
            for (const Rect16 &r : rects) {
                covered = covered || (x >= r.Left() && x <= r.Right() && y >= r.Top() && y <= r.Bottom());
            }
            INFO("x " << x << " y " << y);
            CHECK(painted[y][x] == (covered ? 0 : 1));
        }
    }
}

TEST_CASE("dessin d'une passe : la fenêtre seule sur ses lignes (liste) peinte à part, le même ordre (draw_whole)") {
    // draw_whole peint ce qui est au-dessus de la liste, la liste, puis le reste avec la liste comme rect couvert : la pile
    // ne garde pas les tableaux du fond pendant la liste. Même suite d'opérations que d'une passe, tirages au hasard
    constexpr Rect16 area = { 0, 0, 480, 320 };
    uint32_t seed = 12345;
    const auto rnd = [&](int n) {
        seed = seed * 1103515245u + 12345u;
        return int((seed >> 8) % uint32_t(n));
    };
    for (int trial = 0; trial < 300; ++trial) {
        const int16_t top = int16_t(20 + rnd(60)), bottom = int16_t(top + 40 + rnd(150)); // lignes de la liste
        std::vector<Rect16> rects;
        const size_t big = size_t(rnd(3)); // la liste, à sa place dans l'ordre des fenêtres
        const int count = 2 + rnd(10);
        for (int i = 0; i < count; ++i) {
            if (rects.size() == big) {
                rects.push_back(Rect16::fromLTRB(int16_t(rnd(12)), top, int16_t(468 + rnd(12)), int16_t(bottom + 1)));
            }
            const bool above = rnd(2);
            const int16_t y0 = above ? int16_t(rnd(top)) : int16_t(bottom + 1 + rnd(319 - bottom));
            const int16_t y1 = above ? int16_t(y0 + 1 + rnd(top - y0)) : int16_t(y0 + 1 + rnd(320 - y0));
            const int16_t x0 = int16_t(rnd(460));
            rects.push_back(Rect16::fromLTRB(x0, y0, int16_t(x0 + 1 + rnd(480 - x0)), y1));
        }
        if (rects.size() == big) {
            rects.push_back(Rect16::fromLTRB(0, top, 480, int16_t(bottom + 1)));
        }
        std::vector<std::pair<int, Rect16>> whole, split; // (fenêtre, -1 : fond)
        style::paint_top_down(
            area, std::span<const Rect16>(rects), [&](size_t i) { whole.push_back({ int(i), rects[i] }); }, [&](Rect16 r) { whole.push_back({ -1, r }); });

        // Comme draw_whole : au-dessus (haut < top), la liste, puis le reste avec la liste en tête, déjà peinte
        const auto part = [&](Rect16 a, bool lower) {
            std::vector<size_t> index;
            std::vector<Rect16> in;
            if (lower) {
                index.push_back(big);
                in.push_back(rects[big]);
            }
            for (size_t i = 0; i < rects.size(); ++i) {
                if (i != big && (rects[i].Top() < top) != lower) {
                    index.push_back(i);
                    in.push_back(rects[i]);
                }
            }
            const auto draw = [&](size_t k) {
                if (!(lower && k == 0)) { // la liste, déjà peinte
                    split.push_back({ int(index[k]), in[k] });
                }
            };
            style::paint_top_down(a, std::span<const Rect16>(in), draw, [&](Rect16 r) { split.push_back({ -1, r }); });
        };
        part(Rect16::fromLTRB(0, 0, 480, top), false);
        split.push_back({ int(big), rects[big] });
        part(Rect16::fromLTRB(0, top, 480, 320), true);

        INFO("tirage " << trial);
        REQUIRE(whole.size() == split.size());
        for (size_t i = 0; i < whole.size(); ++i) {
            CHECK(whole[i].first == split[i].first);
            CHECK(whole[i].second == split[i].second);
        }
    }
}

TEST_CASE("carte peinte autour de son contenu : chaque pixel hors du contenu une fois, coins seulement dans leurs carrés") {
    for (const uint8_t bw : { uint8_t(0), uint8_t(2) }) {
        constexpr Rect16 card = { 10, 20, 60, 40 };
        constexpr uint8_t r = 12;
        const std::array<Rect16, 3> parts { {
            { 16, 25, 22, 22 }, // tuile
            { 40, 27, 28, 16 }, // titre, jusqu'au bord droit moins le contour
            { 14, 50, 50, 16 }, // déborde sous la carte : coupé
        } };
        std::array<std::array<int, 80>, 70> painted {};
        std::array<std::array<char, 80>, 70> kind {};
        const auto mark = [&](Rect16 p, char k) {
            for (int y = p.Top(); y <= p.Bottom(); ++y) {
                for (int x = p.Left(); x <= p.Right(); ++x) {
                    ++painted[y][x];
                    kind[y][x] = k;
                }
            }
        };
        style::for_each_frame_piece(card, r, bw, parts, [&](Rect16 p, bool inside) { mark(p, inside ? 'f' : 'b'); }, [&](Rect16 p) { mark(p, 'c'); });
        for (int y = 0; y < 70; ++y) {
            for (int x = 0; x < 80; ++x) {
                const bool in_card = x >= card.Left() && x <= card.Right() && y >= card.Top() && y <= card.Bottom();
                bool in_part = false;
                for (const Rect16 &p : parts) {
                    in_part = in_part || (x >= p.Left() && x <= p.Right() && y >= p.Top() && y <= p.Bottom());
                }
                INFO("bw " << int(bw) << " x " << x << " y " << y);
                CHECK(painted[y][x] == (in_card && !in_part ? 1 : 0));
                if (painted[y][x]) {
                    const int cx = std::min(x - card.Left(), card.Right() - x), cy = std::min(y - card.Top(), card.Bottom() - y);
                    CHECK((kind[y][x] == 'c') == (cx < r && cy < r)); // coins lissés : seulement leurs carrés
                    CHECK((kind[y][x] == 'b') == (kind[y][x] != 'c' && (cx < bw || cy < bw))); // contour droit
                }
            }
        }
    }
}

TEST_CASE("températures : l'arrondi ne bouge qu'au-delà de 0,7 °C d'écart") {
    CHECK(style::held_degrees(215.4f, 215) == 215);
    CHECK(style::held_degrees(215.6f, 215) == 215); // oscillation autour de x,5 : rien ne change
    CHECK(style::held_degrees(214.4f, 215) == 215);
    CHECK(style::held_degrees(215.8f, 215) == 216);
    CHECK(style::held_degrees(214.2f, 215) == 214);
    CHECK(style::held_degrees(23.4f, 0) == 23); // première mesure
    CHECK(style::held_degrees(-1.0f, 23) == -1); // plus de mesure
}

TEST_CASE("températures : INDX sans tête prise, la buse la plus chaude") {
    const float docked[] = { -1, -1, -1 }; // toutes au dock : la première, « --° »
    CHECK(style::hottest(docked) == 0);
    const float one_hot[] = { -1, -1, 215.f, 60.f, -1 }; // la tête 3 vient d'être posée, encore lue
    CHECK(style::hottest(one_hot) == 2);
    const float tie[] = { 40.f, 40.f };
    CHECK(style::hottest(tie) == 0);
    CHECK(style::hottest({}) == 0);
}
