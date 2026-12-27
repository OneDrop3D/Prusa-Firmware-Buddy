// OneDrop3D (27/12) : assistant de la place de l'essuyeur : quatre coins, hauteur, profondeur
#include <feature/od3d/wiper_guide_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d;
using namespace od3d::wiper_guide;

namespace {
constexpr Corners corners { { { 165, -18.5f }, { 199, -18 }, { 198.5f, -11 }, { 164, -11.5f } } };
constexpr bool near(float a, float b) { return a - b < 0.01f && b - a < 0.01f; }
} // namespace

TEST_CASE("essuyeur, assistant : ordre des étapes") {
    Step s = Step::intro;
    for (int i = 0; i < 7; ++i) {
        s = next(s, true);
    }
    CHECK(s == Step::test);
    CHECK(next(Step::corner4, false) == Step::test); // brosse de Prusa, ou essuyeur du châssis : pas de hauteur
    CHECK(previous(Step::corner1) == Step::intro);
    CHECK(previous(Step::corner3) == Step::corner2);
    CHECK((is_corner(Step::corner4) && corner_of(Step::corner4) == 3 && !is_corner(Step::top)));
}

TEST_CASE("essuyeur, assistant : rectangle posé à l'œil") {
    const auto r = rectangle(corners);
    REQUIRE(r);
    CHECK((near(r->x0, 164.5f) && near(r->x1, 198.75f) && near(r->y0, -18.25f) && near(r->y1, -11.25f)));
    const Point p = fourth({ { { 10, 10 }, { 40, 11 }, { 41, 18 }, {} } });
    CHECK((near(p.x, 11) && near(p.y, 17)));
    CHECK_FALSE(rectangle({ { corners[1], corners[0], corners[2], corners[3] } })); // un autre ordre
    CHECK_FALSE(rectangle({ { corners[0], corners[1], corners[2], { 170, -11 } } })); // de travers
    CHECK_FALSE(rectangle({ { { 0, 0 }, { 3, 0 }, { 3, 2 }, { 0, 2 } } })); // trop petit
    CHECK_FALSE(rectangle({ { { 0, 0 }, { 100, 0 }, { 100, 5 }, { 0, 5 } } })); // trop grand
}

TEST_CASE("essuyeur, assistant : place gardée") {
    wiper::Saved s = wiper::with_preset({}, wiper::Kind::brush);
    s.rows = 2;
    s = with_place(s, *rectangle(corners), 0.8f, 0.2f);
    CHECK(wiper::placed(s));
    CHECK((s.rows == 0 && s.depth == 6 && s.z == 80));
    CHECK(near(wiper::rect(s).x1, 198.75f));
    CHECK_FALSE(wiper::placed(with_place(s, *rectangle(corners), 0.2f, -1.5f))); // la tête toucherait le plateau
    s = wiper::with_preset({ .mount = wiper::Mount::frame }, wiper::Kind::silicone);
    CHECK(wiper::placed(with_place(s, *rectangle(corners), 0, 0)));
}

TEST_CASE("essuyeur, assistant : brosse de Prusa décalée") {
    const auto shift = [](float x0, float y0, float x1, float y1) { return brush_shift({ x0, y0, x1, y1 }); };
    auto p = shift(164, -18.5f, 199, -11.5f); // à sa place
    REQUIRE(p);
    CHECK((near(p->x, 0) && near(p->y, 0)));
    p = shift(164, -16.5f, 199, -9.5f); // montée 2 mm trop en arrière
    REQUIRE(p);
    CHECK((near(p->x, 0) && near(p->y, 2)));
    p = shift(169, -18.5f, 204, -11.5f); // trop à droite : juste ce qu'il faut
    REQUIRE(p);
    CHECK(near(p->x, 2.5f));
    p = shift(164, -22, 199, -15.5f); // trop en avant : la course de la tête s'arrête avant le milieu
    REQUIRE(p);
    CHECK(near(p->y, -2));
    CHECK_FALSE(shift(164, -8, 199, -1)); // pas à sa place
    CHECK_FALSE(shift(170, -18, 190, -11)); // trop courte
}
