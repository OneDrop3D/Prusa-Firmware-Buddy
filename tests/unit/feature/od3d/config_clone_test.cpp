// OneDrop3D (30/12) : fichier de réglages d'une imprimante à l'autre ; place du levier des aérations
#include <feature/od3d/config_clone_math_od3d.hpp>
#include <feature/od3d/vents_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <array>
#include <string>

using namespace od3d;

TEST_CASE("réglages exportés : une valeur écrite se relit") {
    std::array<char, config_clone::line_size> out;
    std::array<std::byte, config_clone::max_value> value;
    for (size_t i = 0; i < value.size(); ++i) {
        value[i] = std::byte(i * 37 + 200);
    }
    for (const size_t size : { size_t(1), size_t(26), value.size() }) {
        const size_t n = config_clone::write(out, 'O', 0x01af, { value.data(), size });
        REQUIRE(n == 7 + 2 * size + 1);
        REQUIRE(out[n - 1] == '\n');
        const auto line = config_clone::read({ out.data(), n - 1 });
        REQUIRE(line);
        CHECK(line->store == 'O');
        CHECK(line->id == 0x01af);
        REQUIRE(line->size == size);
        CHECK(std::equal(value.begin(), value.begin() + size, line->value));
    }
    CHECK(config_clone::write(out, 'P', 1, {}) == 0);
    CHECK(config_clone::write({ out.data(), 20 }, 'P', 1, value) == 0);
}

TEST_CASE("réglages exportés : une ligne abîmée est refusée") {
    REQUIRE(config_clone::read("P 00ff=01"));
    for (const char *bad : { "", "P", "P 00ff=", "P 00ff=0", "P 00ff=0g", "P 00fg=01", "X 00ff=01", "P-00ff=01", "P 00ff-01", "P 00FF=01", "P 00ff=011" }) {
        CAPTURE(bad);
        CHECK_FALSE(config_clone::read(bad));
    }
    CHECK_FALSE(config_clone::read("O 0001=" + std::string(2 * config_clone::max_value + 2, '0')));
}

TEST_CASE("aérations : seule une place possible est utilisée") {
    using namespace vents;
    constexpr Limits core_one { -2, 252, -19, -3 };
    constexpr Place prusa { 0, -18, 37, 24, 11, 26 };
    STATIC_REQUIRE(sizeof(Place) == 12);
    CHECK(valid(prusa, core_one));
    CHECK(release(37, 24) == 28.f); // les gestes de Prusa : 4 mm en arrière
    CHECK(release(11, 26) == 22.f);
    const auto with = [&](auto field, int16_t v) {
        Place p = prusa;
        p.*field = v;
        return valid(p, core_one);
    };
    CHECK(with(&Place::y, -10));
    CHECK_FALSE(with(&Place::y, -20)); // hors de la course
    CHECK_FALSE(with(&Place::y, -3)); // sur la ligne d'approche : elle ne toucherait rien
    CHECK_FALSE(with(&Place::open_to, 34)); // ne pousse pas
    CHECK_FALSE(with(&Place::open_to, 120)); // trop loin
    CHECK_FALSE(with(&Place::close_from, -5));
    CHECK_FALSE(with(&Place::close_to, 253));
    CHECK_FALSE(valid(Place {}, core_one));
}
