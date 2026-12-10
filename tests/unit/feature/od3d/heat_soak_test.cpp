// OneDrop3D (08/12) : attentes de stabilisation coupables, et bilan de la file des mouvements par impression ; M1 (10/12).
#include <feature/od3d/heat_soak_od3d.hpp>
#include <feature/od3d/planner_stats_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d;

TEST_CASE("heat_soak: Prusa's waits by default, each switch cuts only its own") {
    CHECK(heat_soak::residency_ms(5, 0, heat_soak::bed_off) == 5000);
    CHECK(heat_soak::residency_ms(5, 0, heat_soak::nozzle_off) == 5000);
    const uint8_t bed_cut = heat_soak::with(0, heat_soak::bed_off, true);
    CHECK(heat_soak::residency_ms(5, bed_cut, heat_soak::bed_off) == 0);
    CHECK(heat_soak::residency_ms(5, bed_cut, heat_soak::nozzle_off) == 5000);
    const uint8_t both = heat_soak::with(bed_cut, heat_soak::nozzle_off, true);
    CHECK(heat_soak::residency_ms(1, both, heat_soak::nozzle_off) == 0);
    CHECK(heat_soak::with(both, heat_soak::bed_off, false) == heat_soak::nozzle_off);
    CHECK(heat_soak::with(both, heat_soak::bed_off, true) == both); // déjà coupée : rien ne change
}

TEST_CASE("planner_stats: difference of the counters, wrap-around included") {
    const planner_stats::Counts start { 0xFFFF'FFF0u, 10, 3 };
    const planner_stats::Counts end { 0x10u, 30, 5 };
    const planner_stats::Counts expected { 0x20u, 20, 2 };
    CHECK(end - start == expected);
}

TEST_CASE("planner_stats: share of unoptimized blocks in permille") {
    const planner_stats::Counts none {}, some { 1000, 25, 0 }, all { 4'000'000'000u, 4'000'000'000u, 0 };
    CHECK(planner_stats::unoptimized_permille(none) == 0); // aucun bloc : pas de division par zéro
    CHECK(planner_stats::unoptimized_permille(some) == 25);
    CHECK(planner_stats::unoptimized_permille(all) == 1000); // sans débordement
}

namespace {
/// n tours de 250 ms dans la même étape
void run(planner_stats::Timeline &t, uint32_t seconds, planner_stats::Phase phase, bool toolchange = false) {
    for (uint32_t i = 0; i < seconds * 4; ++i) {
        t.add(250, phase, toolchange);
    }
}
} // namespace

TEST_CASE("planner_stats: M1, time of each start step, the start ends after 30 s without a step") {
    using planner_stats::Phase;
    planner_stats::Timeline t;
    run(t, 10, Phase::none); // avant la première étape : le départ ne finit pas
    run(t, 60, Phase::heat);
    run(t, 20, Phase::home);
    run(t, 5, Phase::none); // entre deux étapes
    run(t, 40, Phase::probe);
    run(t, 30, Phase::heat);
    CHECK_FALSE(t.done);
    run(t, 29, Phase::none); // purge
    CHECK_FALSE(t.done);
    run(t, 1, Phase::none);
    CHECK(t.done);
    CHECK(t.start_ms == 165'000);
    CHECK(t.seconds(Phase::heat) == 90);
    CHECK(t.seconds(Phase::home) == 20);
    CHECK(t.seconds(Phase::probe) == 40);
    CHECK(t.seconds(Phase::soak) == 0);
    run(t, 600, Phase::none); // impression
    run(t, 12, Phase::heat); // chauffe entre deux matières : après le départ
    CHECK(t.later_ms == 12'000);
    CHECK(t.seconds(Phase::heat) == 90);
    CHECK(t.start_ms == 165'000);
}

TEST_CASE("planner_stats: M1, a tool change keeps the start open and is timed everywhere") {
    using planner_stats::Phase;
    planner_stats::Timeline t;
    run(t, 50, Phase::heat);
    run(t, 45, Phase::none, true); // chargement du filament (T0), sans étape annoncée
    run(t, 10, Phase::none);
    run(t, 20, Phase::probe);
    run(t, 30, Phase::none);
    CHECK(t.done);
    CHECK(t.start_ms == 125'000);
    run(t, 100, Phase::none);
    run(t, 35, Phase::none, true); // changement d'outil pendant l'impression
    CHECK(t.toolchange_ms == 80'000);
    CHECK(t.later_ms == 0);
}

TEST_CASE("planner_stats: M1, seconds are rounded") {
    planner_stats::Timeline t;
    t.add(1499, planner_stats::Phase::soak, false);
    CHECK(t.seconds(planner_stats::Phase::soak) == 1);
    t.add(1, planner_stats::Phase::soak, false);
    CHECK(t.seconds(planner_stats::Phase::soak) == 2);
}
