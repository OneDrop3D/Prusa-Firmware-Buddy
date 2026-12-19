// OneDrop3D (19/12) : le repère de la molette s'éteint après 90 s sans elle, et le premier geste le rallume.
#include <gui/od3d/knob_marker_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using od3d::knob_marker::Marker;

TEST_CASE("knob marker: off after 90 s without the knob, the first gesture only lights it again") {
    Marker m;
    CHECK(m.shown());
    CHECK_FALSE(m.wake(1'000)); // allumé : le geste agit
    CHECK_FALSE(m.step(1'000 + Marker::hide_ms - 1));
    CHECK(m.step(1'000 + Marker::hide_ms));
    CHECK_FALSE(m.shown());
    CHECK_FALSE(m.step(1'000 + 2 * Marker::hide_ms)); // une seule fois
    CHECK(m.wake(500'000));
    CHECK(m.shown());
    CHECK_FALSE(m.wake(500'100));
    CHECK_FALSE(m.step(500'100 + Marker::hide_ms - 1)); // le délai repart du dernier geste
    CHECK(m.step(500'100 + Marker::hide_ms));
}

TEST_CASE("knob marker: the 32-bit clock wraps") {
    Marker m;
    CHECK_FALSE(m.wake(0xFFFF'FF00u));
    CHECK_FALSE(m.step(0x100));
    CHECK(m.step(0xFFFF'FF00u + Marker::hide_ms));
}
