// OneDrop3D : démarrage du ventilateur de la tête, buse froide (heatbreak_start_od3d.hpp)
#include <feature/od3d/heatbreak_start_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <cmath>

using od3d::heatbreak_start::wait;

TEST_CASE("heatbreak fan: cold nozzle, stopped: waits 3 degrees above the target") {
    CHECK(wait(36.2f, 36, 29.7f, 45.f)); // relevé sur la machine le 18/12 : démarrait ici
    CHECK(wait(38.9f, 36, 29.7f, 45.f));
    CHECK_FALSE(wait(39.f, 36, 29.7f, 45.f));
    CHECK_FALSE(wait(80.f, 36, 45.f, 45.f));
}

TEST_CASE("heatbreak fan: hot nozzle or unreadable temperature: Prusa decides") {
    CHECK_FALSE(wait(20.f, 36, 45.1f, 45.f));
    CHECK_FALSE(wait(36.f, 36, 215.f, 45.f));
    CHECK_FALSE(wait(NAN, 36, 25.f, 45.f));
    CHECK_FALSE(wait(36.f, 36, NAN, 45.f));
}
