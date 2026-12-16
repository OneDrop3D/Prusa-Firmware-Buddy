// OneDrop3D (T188) : test de frottement du MMU, analyse des cycles.
#include <feature/od3d/mmu_rub_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace od3d::mmu_rub;

namespace {

/// n cycles réguliers : entrée dans le sélecteur 2 s, arrivée à l'extrudeur 1,2 s, retour 5 s, cycle entier 30 s
std::vector<Times> regular(size_t n) {
    return std::vector<Times>(n, Times { 2000, 1200, 5000, 30000 });
}

Report of(const std::vector<Times> &cycles, uint8_t errors = 0, uint8_t retries = 0, std::vector<Mark> marks = {}, uint8_t speed = 95) {
    return analyse(cycles, errors, retries, marks, speed);
}

} // namespace

TEST_CASE("mmu_rub: median, min and max of each phase") {
    std::vector<uint16_t> odd { 300, 100, 200 };
    PhaseStats s = stats_of(odd, 600);
    CHECK(s.min == 100);
    CHECK(s.median == 200);
    CHECK(s.max == 300);

    std::vector<uint16_t> even { 400, 100, 300, 200 };
    s = stats_of(even, 600);
    CHECK(s.median == 250); // moyenne des deux du milieu
    CHECK(s.min == 100);
    CHECK(s.max == 400);

    CHECK(stats_of({}, 600).median == 0);

    auto cycles = regular(5);
    cycles[1][0] = 2400;
    cycles[3][2] = 4800;
    const Report r = of(cycles);
    CHECK(r.measured == 5);
    CHECK(r.stats[0].min == 2000);
    CHECK(r.stats[0].median == 2000);
    CHECK(r.stats[0].max == 2400);
    CHECK(r.stats[1].median == 1200);
    CHECK(r.stats[2].min == 4800);
    CHECK(r.stats[2].max == 5000);
}

TEST_CASE("mmu_rub: the whole cycle has its statistics, never a verdict") {
    auto cycles = regular(10);
    cycles[3][timed] = 31000;
    cycles[8][timed] = 65000; // un cycle bien plus long : seules ses phases comptent pour le verdict
    const Report r = of(cycles);
    CHECK(r.stats[timed].min == 30000);
    CHECK(r.stats[timed].median == 30000);
    CHECK(r.stats[timed].max == 65000);
    CHECK(r.stats[timed].irregular == 0);
    CHECK(r.verdict == Verdict::clean);
}

TEST_CASE("mmu_rub: a cycle is irregular above the median plus its phase threshold") {
    CHECK(irregular_ms[uint8_t(Phase::selector)] == 600);
    CHECK(irregular_ms[uint8_t(Phase::extruder)] == 1000);
    CHECK(irregular_ms[uint8_t(Phase::unload)] == 600);

    auto cycles = regular(10);
    cycles[2][0] = 2000 + 600; // à la limite : régulier
    cycles[4][1] = 1200 + 1000;
    cycles[6][2] = 5000 + 600;
    Report r = of(cycles);
    CHECK(r.stats[0].irregular == 0);
    CHECK(r.stats[1].irregular == 0);
    CHECK(r.stats[2].irregular == 0);
    CHECK(r.verdict == Verdict::clean);

    cycles[2][0] = 2000 + 601;
    r = of(cycles);
    CHECK(r.stats[0].irregular == 1);
    CHECK(r.verdict == Verdict::slip_load);

    // 900 ms de trop à l'arrivée à l'extrudeur : sous son seuil (20 mm à 20 mm/s)
    cycles = regular(10);
    cycles[4][1] = 1200 + 900;
    CHECK(of(cycles).verdict == Verdict::clean);
    cycles[4][1] = 1200 + 1001;
    CHECK(of(cycles).verdict == Verdict::slip_load);

    cycles = regular(10);
    cycles[6][2] = 5000 + 601;
    cycles[7][2] = 5000 + 2000;
    r = of(cycles);
    CHECK(r.stats[2].irregular == 2);
    CHECK(r.verdict == Verdict::slip_unload);
}

TEST_CASE("mmu_rub: one verdict, in the plan's order") {
    auto cycles = regular(10);
    cycles[1][1] = 4000; // aller
    cycles[2][2] = 9000; // retour
    CHECK(of(cycles, 1, 2).verdict == Verdict::error);
    CHECK(of(cycles, 0, 2).verdict == Verdict::slip_load);
    cycles[1][1] = 1200;
    CHECK(of(cycles, 0, 2).verdict == Verdict::slip_unload);
    cycles[2][2] = 5000;
    CHECK(of(cycles, 0, 2).verdict == Verdict::retries);
    CHECK(of(cycles).verdict == Verdict::clean);
}

TEST_CASE("mmu_rub: under 5 cycles, no slipping verdict") {
    auto cycles = regular(4);
    cycles[3][1] = 9000;
    Report r = of(cycles);
    CHECK(r.measured == 4);
    CHECK(r.stats[1].irregular == 1); // compté, mais pas jugé
    CHECK(r.verdict == Verdict::too_few);
    CHECK(of(cycles, 0, 1).verdict == Verdict::retries);
    CHECK(of(cycles, 1).verdict == Verdict::error);
    CHECK(of({}).verdict == Verdict::too_few);
    CHECK(of({}).stats[0].max == 0);

    cycles.push_back(Times { 2000, 1200, 5000, 30000 }); // le 5e cycle : jugé
    CHECK(of(cycles).verdict == Verdict::slip_load);
}

TEST_CASE("mmu_rub: Prusa speed advised only above it, when something is wrong") {
    auto cycles = regular(10);
    CHECK_FALSE(of(cycles, 0, 0, {}, 115).advise_prusa_speed); // rien d'anormal
    CHECK(of(cycles, 0, 1, {}, 115).advise_prusa_speed); // réessais
    CHECK(of(cycles, 1, 0, {}, 115).advise_prusa_speed); // erreur
    CHECK_FALSE(of(cycles, 1, 0, {}, 95).advise_prusa_speed); // déjà la vitesse de Prusa
    CHECK_FALSE(of(regular(3), 0, 0, {}, 115).advise_prusa_speed); // trop peu de cycles
    cycles[0][2] = 9000;
    CHECK(of(cycles, 0, 0, {}, 96).advise_prusa_speed); // glissement au retour
}

TEST_CASE("mmu_rub: rubbing marks counted per phase, the most cited one") {
    const std::vector<Mark> marks {
        { 1, Phase::tube },
        { 2, Phase::unload },
        { 2, Phase::unload },
        { 3, Phase::other },
        { 7, Phase::unload },
        { 9, Phase::tube },
    };
    const Report r = of(regular(10), 0, 0, marks);
    CHECK(r.marks[uint8_t(Phase::selector)] == 0);
    CHECK(r.marks[uint8_t(Phase::extruder)] == 0);
    CHECK(r.marks[uint8_t(Phase::unload)] == 3);
    CHECK(r.marks[uint8_t(Phase::tube)] == 2);
    CHECK(r.marks[uint8_t(Phase::other)] == 1);
    CHECK(r.most_marked == Phase::unload);
    CHECK(r.verdict == Verdict::clean); // les marques ne changent pas le verdict

    // Égalité : la première phase dans l'ordre
    CHECK(of(regular(10), 0, 0, { { 1, Phase::other }, { 2, Phase::extruder } }).most_marked == Phase::extruder);
    // Une phase inconnue compte dans « autre »
    CHECK(of(regular(10), 0, 0, { { 1, Phase(42) } }).marks[uint8_t(Phase::other)] == 1);
}
