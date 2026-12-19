// OneDrop3D (19/12) : le vrai régulateur de Prusa avec notre seuil, sur un modèle simple (barrière refroidie par l'air et
// le ventilateur, réchauffée par la buse). Un pas par seconde, comme LocalHotend::manage_heatbreak().
#include <heatbreak_regulator.hpp>

#include <catch2/catch_test_macros.hpp>
#include <algorithm>

namespace {

struct Result {
    int starts = 0;
    float stopped_at = 0; ///< barrière au premier arrêt
    bool running = false;
};

Result run(float heatbreak, float nozzle, float air, float fan_effect, int16_t target, int seconds) {
    HeatbreakRegulator regulator;
    Result r;
    for (int t = 0; t < seconds; ++t) {
        const float pwm = regulator.step({ .current_temp = heatbreak, .target_temp = target, .current_hotend_temp = nozzle });
        r.starts += pwm > 0 && !r.running;
        if (pwm <= 0 && r.running && r.stopped_at == 0) {
            r.stopped_at = heatbreak;
        }
        r.running = pwm > 0;
        nozzle += (air - nozzle) * 0.004f;
        heatbreak += (nozzle - heatbreak) * 0.004f + (air - heatbreak) * (0.002f + fan_effect * pwm / 255);
    }
    return r;
}

} // namespace

TEST_CASE("heatbreak regulator: started cold, one start and down to the target") {
    for (float from : { 44.5f, 48.f, 55.f }) {
        for (float air : { 22.f, 28.f, 34.f }) {
            for (float fan_effect : { 0.01f, 0.03f, 0.06f, 0.15f }) {
                for (int16_t target : { 35, 36 }) {
                    CAPTURE(from, air, fan_effect, target);
                    const Result r = run(from, 30, air, fan_effect, target, 4 * 3600);
                    CHECK(r.starts == 1);
                    CHECK_FALSE(r.running);
                    CHECK(r.stopped_at <= float(target));
                }
            }
        }
    }
}

TEST_CASE("heatbreak regulator: after a print, down to the target, then silent") {
    for (float air : { 22.f, 28.f, 33.f }) {
        CAPTURE(air);
        const Result r = run(38, 215, air, 0.06f, 36, 4 * 3600);
        CHECK(r.starts == 1);
        CHECK_FALSE(r.running);
        CHECK(r.stopped_at <= 36.f);
    }
}

TEST_CASE("heatbreak regulator: cold nozzle, 38 degrees: never starts") {
    CHECK(run(38, 30, 38, 0.06f, 35, 3600).starts == 0);
}

TEST_CASE("heatbreak regulator: hot nozzle: always runs, even with a cold heatbreak") {
    HeatbreakRegulator regulator;
    for (int t = 0; t < 600; ++t) {
        CHECK(regulator.step({ .current_temp = 25, .target_temp = 36, .current_hotend_temp = 215 }) >= 55);
    }
}
