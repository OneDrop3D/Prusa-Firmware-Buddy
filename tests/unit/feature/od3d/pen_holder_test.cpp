// OneDrop3D (19/12) : l'input shaper gardé avec et sans le porte-stylo.
#include <feature/od3d/pen_holder_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::pen_holder;
using od3d::calib_registry::Record;
using od3d::calib_registry::Result;

namespace {
Shaper shaper(float x, float y, uint8_t version, uint16_t reserved) {
    Shaper s { .known = true };
    s.x = { .type = input_shaper::Type::mzv, .frequency = x, .damping_ratio = 0.1f, .vibration_reduction = 20.f };
    s.y = { .type = input_shaper::Type::mzv, .frequency = y, .damping_ratio = 0.1f, .vibration_reduction = 20.f };
    s.calib = Record { .version = version, .result = version ? Result::ok : Result::none, .reserved = reserved };
    return s;
}
} // namespace

TEST_CASE("pen holder: first time on, the values stay and the calibration is to do") {
    const Shaper bare = shaper(62.2f, 46.8f, 2, 0x4241);
    const Shaper on = swapped(bare, Shaper {});
    CHECK(on.x == bare.x);
    CHECK(on.y == bare.y);
    CHECK(on.calib.version == 0);
    CHECK(on.calib.result == Result::none);
    CHECK(on.calib.reserved == 0x4241); // l'état d'autres calibrations, rangé là
}

TEST_CASE("pen holder: each mounting gets its own values back") {
    const Shaper bare = shaper(62.2f, 46.8f, 2, 0x4241), with = shaper(59.6f, 47.0f, 2, 0x0001);
    Shaper now = swapped(with, bare); // retiré
    CHECK(now.x == bare.x);
    CHECK(now.calib.version == 2);
    CHECK(now.calib.reserved == 0x0001); // celui d'aujourd'hui, pas celui du jour de l'échange
    now = swapped(now, with); // remonté
    CHECK(now.x == with.x);
    CHECK(now.y == with.y);
}

TEST_CASE("pen holder: removed without a calibration, nothing is lost") {
    const Shaper bare = shaper(62.2f, 46.8f, 2, 0);
    const Shaper on = swapped(bare, Shaper {});
    CHECK(swapped(on, bare) == bare);
}
