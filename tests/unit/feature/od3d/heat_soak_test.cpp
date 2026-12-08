// OneDrop3D (08/12) : attentes de stabilisation coupables, et bilan de la file des mouvements par impression.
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
