// OneDrop3D : lecture d'un nombre de G-code sans strtof, au bit près
#include <gcode/fast_float_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

using od3d::fast_float;

namespace {
bool same(const std::string &number, const char *after = "") {
    float fast;
    return !fast_float((number + after).c_str(), fast) || std::bit_cast<uint32_t>(fast) == std::bit_cast<uint32_t>(std::strtof(number.c_str(), nullptr));
}
} // namespace

TEST_CASE("fast_float : même résultat que strtof") {
    int wrong = 0;
    for (uint32_t digits = 0; digits <= (1u << 24); digits += 97) {
        for (int decimals = 0; decimals <= 10; ++decimals) {
            char text[32];
            snprintf(text, sizeof(text), "%0*u", decimals + 1, unsigned(digits));
            std::string number = text;
            number.insert(number.size() - decimals, ".");
            wrong += !same(number, "Y12.5") + !same("-" + number, "E.013");
        }
    }
    CHECK(wrong == 0);
}

TEST_CASE("fast_float : fin du nombre, et ce qui reste à strtof") {
    float value = 0;
    CHECK((fast_float("125.123Y105.1E.0133", value) && value == 125.123f));
    CHECK((fast_float(".01337", value) && value == .01337f));
    CHECK((fast_float("-0", value) && std::signbit(value)));
    CHECK((fast_float("0X10", value) && value == 0)); // « G1 Y0X10 » ; strtof lit 0x10
    CHECK((fast_float("12E5", value) && value == 12)); // « X12E5 » : E est l'extrudeur
    for (const char *left : { "", "-", ".", " 5", "inf", "nan", "16777217", "0.12345678901" }) {
        CHECK_FALSE(fast_float(left, value));
    }
}
