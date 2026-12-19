// OneDrop3D : ventilateur de la tête, buse froide (heatbreak_start_od3d.hpp)
#include <feature/od3d/heatbreak_start_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <cmath>

using od3d::heatbreak_start::must_cool;
using od3d::heatbreak_start::wait;

TEST_CASE("heatbreak fan: cold nozzle, stopped: waits for 44 degrees") {
    CHECK(wait(38.f, 35, 29.7f)); // relevé par l'utilisateur le 19/12 : démarrait ici
    CHECK(wait(43.9f, 36, 29.7f));
    CHECK_FALSE(wait(44.f, 36, 29.7f));
    CHECK_FALSE(wait(80.f, 36, 45.f));
}

TEST_CASE("heatbreak fan: a higher target (ABS, PC) keeps its 3 degrees") {
    CHECK(wait(47.9f, 45, 30.f));
    CHECK_FALSE(wait(48.f, 45, 30.f));
    CHECK_FALSE(wait(68.f, 65, 30.f));
}

TEST_CASE("heatbreak fan: hot nozzle or unreadable temperature: Prusa decides") {
    CHECK_FALSE(wait(20.f, 36, 45.1f));
    CHECK_FALSE(wait(36.f, 36, 215.f));
    CHECK_FALSE(wait(NAN, 36, 25.f));
    CHECK_FALSE(wait(36.f, 36, NAN));
}

TEST_CASE("heatbreak fan: once running, it cools down to the target") {
    CHECK(must_cool(true, 43.f, 36));
    CHECK(must_cool(true, 36.1f, 36));
    CHECK_FALSE(must_cool(true, 36.f, 36));
    CHECK_FALSE(must_cool(false, 43.f, 36));
    CHECK_FALSE(must_cool(true, NAN, 36));
}
