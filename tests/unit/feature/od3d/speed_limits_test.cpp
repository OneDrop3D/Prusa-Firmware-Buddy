// OneDrop3D (T228) : niveaux des limites de vitesse
#include <feature/od3d/speed_limits_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::speed_limits;

TEST_CASE("speed_limits: Prusa's level by default, and for any unknown saved value") {
    CHECK(level_of(0) == Level::prusa);
    CHECK(level_of(2) == Level::full);
    CHECK(level_of(3) == Level::prusa);
    CHECK(level_of(0xff) == Level::prusa);
}

TEST_CASE("speed_limits: each level allows more than the one before, from Prusa's 350 mm/s and 10000 mm/s2") {
    CHECK(ceiling(Level::prusa).feedrate == 350.f);
    CHECK(ceiling(Level::prusa).acceleration == 10000);
    for (std::size_t i = 1; i < ceilings.size(); ++i) {
        CHECK(ceilings[i].feedrate > ceilings[i - 1].feedrate);
        CHECK(ceilings[i].acceleration > ceilings[i - 1].acceleration);
    }
}
