/// OneDrop3D (F6) : température minimale, sur des courbes synthétiques.
#include <feature/od3d/spool_calib_math_od3d.hpp>
#include <feature/od3d/pa_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <bit>
#include <cmath>
#include <vector>

using namespace od3d::calib;
using Catch::Matchers::WithinAbs;

namespace {

} // namespace

namespace {

/// Force qui croît quand la température baisse : f = 50·exp(k·(t0 − t))
std::vector<StepPoint> temperature_sweep(float k, float sign = 1.f, int16_t t0 = 215, int16_t floor = 180, int16_t step = 5) {
    std::array<int16_t, 24> temps;
    const size_t n = temperature_steps(t0, floor, step, temps);
    std::vector<StepPoint> pts;
    for (size_t i = 0; i < n; ++i) {
        const float f = 50.f * std::exp(k * float(t0 - temps[i]));
        pts.push_back({ float(temps[i]), sign * f, 0.03f * f });
    }
    return pts;
}

} // namespace

TEST_CASE("od3d F6: lowest temperature under the force threshold", "[od3d][calib]") {
    // Rapport 1,5 atteint 20,3 °C sous 215 : 195 °C passe (1,49), 190 °C non (1,65)
    const auto pts = temperature_sweep(0.02f);
    const MinTemp m = find_min_temperature(pts, 180.f);
    REQUIRE(m.fit == MinTempFit::found);
    CHECK(m.temperature == 195.f);
    CHECK(m.index == 5);
    CHECK_THAT(m.reference_g, WithinAbs(50.0, 1e-3));
}

TEST_CASE("od3d F6: other sign and other threshold", "[od3d][calib]") {
    const auto pts = temperature_sweep(0.02f, -1.f);
    const MinTemp m = find_min_temperature(pts, 180.f, { .max_ratio = 2.f });
    REQUIRE(m.fit == MinTempFit::found);
    CHECK(m.sign == -1.f);
    CHECK(m.temperature == 185.f); // exp(0,6) = 1,82 ; exp(0,7) = 2,01
}

TEST_CASE("od3d F6: floor reached", "[od3d][calib]") {
    const auto pts = temperature_sweep(0.005f);
    const MinTemp m = find_min_temperature(pts, 180.f);
    CHECK(m.fit == MinTempFit::floor_reached);
    CHECK(m.temperature == 180.f);
    // Série interrompue avant le plancher
    const MinTemp partial = find_min_temperature(std::span<const StepPoint>(pts.data(), 4), 180.f);
    CHECK(partial.fit == MinTempFit::not_reached);
    CHECK(partial.temperature == 200.f);
}

TEST_CASE("od3d F6: a noisy step is not acceptable", "[od3d][calib]") {
    auto pts = temperature_sweep(0.005f);
    pts[3].noise_g = 0.4f * pts[3].force_g; // 200 °C : filament qui accroche
    const MinTemp m = find_min_temperature(pts, 180.f);
    REQUIRE(m.fit == MinTempFit::found);
    CHECK(m.temperature == 205.f);
}

TEST_CASE("od3d F6: weak signal and too few points", "[od3d][calib]") {
    std::vector<StepPoint> pts { { 215, 1.f, 0.1f }, { 210, 1.2f, 0.1f } };
    CHECK(find_min_temperature(pts, 180.f).fit == MinTempFit::weak_signal);
    CHECK(find_min_temperature(std::span<const StepPoint>(pts.data(), 1), 180.f).fit == MinTempFit::too_few_points);
}

TEST_CASE("od3d F6: the force falls, the filament no longer pushes", "[od3d][calib]") {
    // Audit du 22/12, n° 41 : bobine finie au milieu de la descente, rien à enregistrer
    std::vector<StepPoint> pts { { 215, 100, 2 }, { 210, 106, 2 }, { 205, 113, 2 }, { 200, 4, 1 }, { 195, 0, 0 } };
    CHECK(find_min_temperature(pts, 180.f).fit == MinTempFit::weak_signal);
    // Une baisse de bruit ou de début de série ne fait pas échouer une bonne mesure
    pts = { { 215, 100, 2 }, { 210, 70, 2 }, { 205, 90, 2 }, { 200, 105, 2 } };
    CHECK(find_min_temperature(pts, 200.f).fit == MinTempFit::floor_reached);
}

TEST_CASE("od3d F6: temperature steps", "[od3d][calib]") {
    std::array<int16_t, 24> t;
    REQUIRE(temperature_steps(215, 180, 5, t) == 8);
    CHECK(t[0] == 215);
    CHECK(t[7] == 180);
    REQUIRE(temperature_steps(215, 182, 5, t) == 8);
    CHECK(t[6] == 185);
    CHECK(t[7] == 182);
    CHECK(temperature_steps(180, 180, 5, t) == 0);
    CHECK(temperature_steps(215, 180, 0, t) == 0);
    std::array<int16_t, 3> small;
    CHECK(temperature_steps(215, 180, 5, small) == 3);
}

TEST_CASE("od3d F6: values of another nozzle or material are ignored (M-02)", "[od3d][calib]") {
    namespace pa = od3d::pa;
    Record r;
    r.min_temperature = 190;
    r.key = pa::make_key(400, false, "PLA");
    CHECK(pa::if_key(r, r.key) == r);

    // Buse 0,6, ou PETG chargé par le menu de Prusa
    for (const uint8_t key : { pa::make_key(600, false, "PLA"), pa::make_key(400, false, "PETG") }) {
        CHECK_FALSE(pa::if_key(r, key).has_min_temperature());
    }

    // Mesure d'avant la clé (octet de réserve à 0) : adoptée une fois avec la clé de maintenant, puis lue normalement
    Record legacy = r;
    legacy.key = 0;
    CHECK_FALSE(pa::if_key(legacy, r.key).has_min_temperature());
    CHECK(pa::adopt(legacy, r.key, legacy.has_min_temperature()));
    CHECK(pa::if_key(legacy, r.key).min_temperature == 190);
}

TEST_CASE("od3d F6: a record saved with the retired max flow keeps its minimum temperature", "[od3d][calib]") {
    const std::array<uint8_t, sizeof(Record)> saved { 185, 0, 215, 0, 190, 0, 1, 7 }; // 18,5 mm³/s à 215 °C, 190 °C, borne basse, clé 7
    const auto r = std::bit_cast<Record>(saved);
    CHECK(r.min_temperature == 190);
    CHECK(r.key == 7);
    CHECK(below_min_temperature(185, r));
}

TEST_CASE("od3d F6: alert before printing under the measured minimum temperature", "[od3d][calib]") {
    Record r;
    r.min_temperature = 195;
    CHECK(below_min_temperature(190, r)); // le fichier demande moins que le minimum mesuré
    CHECK_FALSE(below_min_temperature(195, r)); // au minimum : pas d'alerte
    CHECK_FALSE(below_min_temperature(215, r));
    CHECK_FALSE(below_min_temperature(0, r)); // température absente du fichier
    CHECK_FALSE(below_min_temperature(190, Record {})); // pas mesurée (ou autre buse, autre matière : record() vide)
    r.flags = Record::temperature_floor; // plancher atteint : la vraie minimale est peut-être plus basse
    CHECK_FALSE(below_min_temperature(190, r));
}
