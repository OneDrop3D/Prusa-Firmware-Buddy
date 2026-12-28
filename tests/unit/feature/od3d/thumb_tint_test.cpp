// OneDrop3D (28/12) : la vignette aux couleurs des bobines choisies
#include <gui/od3d/thumb_tint_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using od3d::ThumbTint;

namespace {

const Color orange = Color::from_raw(0xFF8000), blue = Color::from_raw(0x3EC0FF), black = Color::from_raw(0x101010), violet = Color::from_raw(0x7B2FBE);

qoi::Pixel lit(Color c, float shade, int gloss = 0) {
    const auto f = [&](uint8_t v) { return uint8_t(std::min(255.f, v * shade + gloss)); };
    return { f(c.r), f(c.g), f(c.b), 255 };
}

bool near(qoi::Pixel a, qoi::Pixel b) {
    return std::abs(a.r - b.r) <= 3 && std::abs(a.g - b.g) <= 3 && std::abs(a.b - b.b) <= 3 && a.a == b.a;
}

ThumbTint one(Color file, Color spool) {
    ThumbTint t;
    t.add(file, spool);
    return t;
}

} // namespace

TEST_CASE("od3d thumb tint: light and gloss are kept, the colour changes") {
    const ThumbTint t = one(orange, violet);
    for (const float shade : { 0.35f, 0.6f, 0.82f, 1.f }) {
        CHECK(near(t.apply(lit(orange, shade)), lit(violet, shade)));
    }
    CHECK(near(t.apply(lit(orange, 0.7f, 20)), lit(violet, 0.7f, 20)));
}

TEST_CASE("od3d thumb tint: what is not the file's colour is left alone") {
    const ThumbTint t = one(orange, violet);
    CHECK(near(t.apply({ 60, 60, 60, 255 }), { 60, 60, 60, 255 })); // le plateau
    CHECK(near(t.apply({ 35, 153, 142, 255 }), { 35, 153, 142, 255 })); // un autre trancheur
    CHECK(near(t.apply({ 255, 128, 0, 0 }), { 255, 128, 0, 0 })); // transparent
    CHECK(near(ThumbTint {}.apply(lit(orange, 0.8f)), lit(orange, 0.8f)));
    CHECK(near(one(orange, orange).apply(lit(orange, 0.8f, 9)), lit(orange, 0.8f, 9)));
    CHECK(near(one(Color::from_raw(0xFFFFFF), violet).apply({ 60, 60, 60, 255 }), { 60, 60, 60, 255 })); // pièce blanche sur plateau gris
}

TEST_CASE("od3d thumb tint: from and to black") {
    // Pièce noire dans le trancheur, bobine violette : violette, plus claire là où elle brille
    const ThumbTint t = one(black, violet);
    const qoi::Pixel dull = t.apply(lit(black, 0.5f)), shiny = t.apply(lit(black, 0.5f, 30));
    CHECK(dull.b > dull.r);
    CHECK(dull.r > dull.g);
    CHECK(shiny.b > dull.b + 40);
    // Bobine noire : sombre, sans se perdre dans le fond
    const qoi::Pixel p = one(blue, black).apply(lit(blue, 0.8f));
    CHECK((p.r > 35 && p.r < 70));
}

TEST_CASE("od3d thumb tint: each tool its own spool") {
    ThumbTint t = one(orange, blue);
    t.add(blue, black);
    CHECK(near(t.apply(lit(orange, 0.8f)), lit(blue, 0.8f)));
    CHECK(t.apply(lit(blue, 0.8f)).b < 70);
}
