// OneDrop3D (T288) : commandes de la maison connectée (feature/od3d/home_od3d.hpp)
#include <catch2/catch_test_macros.hpp>
#include <feature/od3d/home_od3d.hpp>

using namespace od3d::home;
using Key = Command::Key;

TEST_CASE("home: accepted commands") {
    CHECK(parse("theme/0") == Command { Key::theme, 0 });
    CHECK(parse("theme/231") == Command { Key::theme, 231 });
    CHECK(parse("screen/10") == Command { Key::screen, 10 });
    CHECK(parse("screen/100") == Command { Key::screen, 100 });
    CHECK(parse("screen/off") == Command { Key::screen_on, 0 });
    CHECK(parse("screen/on") == Command { Key::screen_on, 1 });
    CHECK(parse("light/0") == Command { Key::light, 0 });
    CHECK(parse("light/255") == Command { Key::light, 255 });
    CHECK(parse("bar/auto") == Command { Key::bar, bar_auto });
    CHECK(parse("bar/000000") == Command { Key::bar, 0 });
    CHECK(parse("bar/fF8000") == Command { Key::bar, 0xFF8000 });
}

TEST_CASE("home: refused commands") {
    for (const char *text : { "", "/", "theme", "theme/", "theme/256", "theme/-1", "theme/1/2", "theme/1 ", "theme/a", "screen/0", "screen/ON", "light/off", "screen/9", "screen/101",
             "light/256", "light/99999999999999999999", "bar/", "bar/fff", "bar/gg0000", "bar/ff00000", "bar/-00001", "heat/200", "Theme/1" }) {
        CAPTURE(text);
        CHECK(!parse(text));
    }
}
