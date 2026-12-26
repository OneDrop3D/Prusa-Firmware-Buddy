// OneDrop3D : nos fonctions à la place de celles de newlib (feature/od3d/newlib_od3d.c), contre la bibliothèque du PC
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

// Renommées par CMakeLists.txt, sauf la réduction des angles, que seul newlib connaît
extern "C" {
double od3d_strtod(const char *, char **);
float od3d_strtof(const char *, char **);
double od3d_exp(double);
double od3d_hypot(double, double);
float __aeabi_l2f(int64_t);
int32_t __ieee754_rem_pio2(double, double *);
int32_t __ieee754_rem_pio2f(float, float *);
}

TEST_CASE("newlib : un nombre de G-code, lu au bit près") {
    for (const char *text : { "", "-", "+", ".", "-.", "5", "5.", ".5", "-0", "-0.0", "1.2.3", "1e", "1e+", "1e5", "1E-3x", "  12.5", "\t\n 3", "12,5", "1 2",
             "--5", "5e--3", "1e400", "1e-400", "0e999", "1e22", "00012.500", "123.456", "0.30000000000000004", "123456789012345678901234567890" }) {
        CAPTURE(text);
        char *end, *our_end;
        const float expected = float(std::strtod(text, &end)), value = od3d_strtof(text, &our_end);
        CHECK(std::memcmp(&expected, &value, sizeof(value)) == 0);
        CHECK(our_end == end);
    }
    // Tout ce qu'un trancheur écrit : jusqu'à 5 décimales
    for (int i = -400000; i <= 400000; i += 7) {
        const std::string text = std::to_string(i / 1000.0 + i / 1e8);
        if (std::strtof(text.c_str(), nullptr) != od3d_strtof(text.c_str(), nullptr)) {
            FAIL(text);
        }
    }
    // Pas des nombres pour nous : rien de lu
    for (const char *text : { "nan", "inf", "-inf" }) {
        char *end;
        CHECK(od3d_strtod(text, &end) == 0);
        CHECK(end == text);
    }
}

TEST_CASE("newlib : exp et hypot") {
    for (double x = -700; x <= 700; x += 0.37) {
        CHECK_THAT(od3d_exp(x), Catch::Matchers::WithinRel(std::exp(x), 3e-16));
    }
    CHECK(od3d_exp(0) == 1);
    CHECK(od3d_exp(-1000) == 0);
    CHECK(std::isinf(od3d_exp(1000)));
    CHECK(std::isnan(od3d_exp(NAN)));
    CHECK(od3d_hypot(3, -4) == 5);
}

TEST_CASE("newlib : int64_t vers float, un seul arrondi") {
    for (int shift = 0; shift < 63; ++shift) {
        for (const int64_t low : { -1, 0, 1 }) { // autour d'un nombre à mi-chemin entre deux float
            const int64_t x = (int64_t(0x1000001) << shift >> 1) + low;
            CHECK(__aeabi_l2f(x) == float(x));
            CHECK(__aeabi_l2f(-x) == float(-x));
        }
    }
}

TEST_CASE("newlib : angle ramené entre -pi/4 et pi/4") {
    const auto check = [](double x, int32_t n, double rest, double tolerance) {
        CAPTURE(x);
        const double expected = (n & 3) == 0 ? std::sin(rest) : (n & 3) == 1 ? std::cos(rest)
            : (n & 3) == 2                                                   ? -std::sin(rest)
                                                                             : -std::cos(rest);
        CHECK(std::fabs(rest) < 0.79);
        CHECK_THAT(expected, Catch::Matchers::WithinAbs(std::sin(x), tolerance));
    };
    for (double x = -2000; x <= 2000; x += 1.37) {
        double y[2];
        const int32_t n = __ieee754_rem_pio2(x, y);
        check(x, n, y[0] + y[1], 2e-16);
        float yf[2];
        const int32_t nf = __ieee754_rem_pio2f(float(x), yf);
        check(double(float(x)), nf, double(yf[0]) + double(yf[1]), 1e-9);
    }
    for (int k = 1; k < 200; ++k) { // tout près de k·pi/2 : là où la soustraction perd ses bits
        double y[2];
        const double x = k * 1.5707963267948966;
        check(x, __ieee754_rem_pio2(x, y), y[0] + y[1], 2e-16);
    }
}
