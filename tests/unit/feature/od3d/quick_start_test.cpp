// OneDrop3D (T213) : départ rapide (M2030) — températures refusées, ordre des étapes, temps de chauffe restant, et les
// trois cas de la bobine au premier T (gardée, une autre, extrudeur vide)
#include <feature/od3d/filament_memory_math_od3d.hpp>
#include <feature/od3d/quick_start_od3d.hpp>

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <span>

using namespace od3d::quick_start;
namespace fm = od3d::filament_memory;

namespace {

// Limites de la CORE One : plateau 125 - 5, buse 305 - 15
constexpr auto read_c1(std::optional<int16_t> b, std::optional<int16_t> s, std::optional<int16_t> p, std::optional<int16_t> c = std::nullopt) {
    return read(b, s, p, c, 120, 290);
}

int rank(std::span<const Step> steps, Step s) {
    return int(std::ranges::find(steps, s) - steps.begin());
}

} // namespace

TEST_CASE("quick start: temperatures of the file") {
    CHECK(read_c1(60, 225, 170, 20) == Temps { 60, 225, 170, 20 }); // PLA, fichier réel du 19/12
    CHECK(read_c1(60, 225, 170) == Temps { 60, 225, 170, std::nullopt }); // sans C : chambre inchangée
    CHECK(read_c1(0, 225, 160, 0)); // plateau et chambre éteints, palpage à 160 (MBL160)
    CHECK(read_c1(120, 290, 265)); // PC
    CHECK(read_c1(60, 210, 210)); // palpage à la température d'impression
}

TEST_CASE("quick start: wrong temperatures are refused") {
    CHECK_FALSE(read_c1(std::nullopt, 225, 170)); // il en manque une
    CHECK_FALSE(read_c1(60, std::nullopt, 170));
    CHECK_FALSE(read_c1(60, 225, std::nullopt));
    CHECK_FALSE(read_c1(-1, 225, 170));
    CHECK_FALSE(read_c1(121, 225, 170));
    CHECK_FALSE(read_c1(60, 291, 170));
    CHECK_FALSE(read_c1(60, 225, 154)); // trop froid : le filament ne recule pas
    CHECK_FALSE(read_c1(60, 225, 0));
    CHECK_FALSE(read_c1(60, 225, 226)); // palpage plus chaud que l'impression
    CHECK_FALSE(read_c1(60, 225, 170, -5));
}

TEST_CASE("quick start: order of the steps") {
    using enum Step;
    const auto pla = order(170);
    CHECK(std::ranges::equal(pla, std::array { heat, home, bed_near, clean, bed, soak, probe, purge_zone, mesh, park, nozzle }));
    CHECK(std::ranges::equal(order(160), pla)); // MBL160

    for (const int16_t p : { 155, 160, 170, 171, 210, 230, 265 }) {
        const auto steps = order(p);
        for (uint8_t i = 0; i < steps.size(); ++i) {
            CHECK(std::ranges::count(steps, Step(i)) == 1); // chaque étape, une fois
        }
        CHECK(rank(steps, home) < rank(steps, clean)); // jamais toucher le plateau sans origine
        CHECK(rank(steps, clean) < rank(steps, probe)); // ni le palper avec une buse sale
        CHECK(rank(steps, bed) < rank(steps, soak)); // ni avant que le plateau soit chaud et stable
        CHECK(rank(steps, soak) < rank(steps, probe));
        CHECK(rank(steps, probe) < rank(steps, purge_zone)); // la pièce avant toute chauffe vers l'impression
        CHECK(rank(steps, purge_zone) < rank(steps, mesh));
        CHECK(steps.back() == nozzle);
        // Buse chaude (flexibles, PC, PA, 230 après une mesure automatique du PA) : rien n'attend entre le nettoyage et le palpage
        CHECK((rank(steps, probe) == rank(steps, clean) + 1) == (p > 170));
    }
}

TEST_CASE("quick start: heating time left for the bed") {
    BedEta eta;
    CHECK(eta.left_ms(1000, 25, 60) == BedEta::unknown); // vitesse pas encore connue
    CHECK(eta.left_ms(1000 + BedEta::window_ms - 1, 27, 60) == BedEta::unknown);
    // 0,4 °C/s : 25 + 3,2 = 28,2 ; il manque 31,8 °C, 79,5 s
    const uint32_t left = eta.left_ms(1000 + BedEta::window_ms, 28.2f, 60);
    CHECK(left > 79'000);
    CHECK(left < 80'000);

    SECTION("ready, off, or too hot: nothing to wait for") {
        CHECK(eta.left_ms(10'000, 59.1f, 60) == 0);
        CHECK(eta.left_ms(10'000, 60, 60) == 0);
        CHECK(eta.left_ms(10'000, 100, 60) == 0);
        CHECK(eta.left_ms(10'000, 25, 0) == 0);
        CHECK(BedEta {}.left_ms(0, 60, 60) == 0); // préchauffé : dès le premier appel
    }
    SECTION("the target changes") {
        CHECK(eta.left_ms(10'000, 28.6f, 100) > 170'000);
    }
    SECTION("a bed that cools down or stalls is never almost ready") {
        CHECK(eta.left_ms(1000 + 2 * BedEta::window_ms, 28.2f, 60) == BedEta::unknown);
        CHECK(eta.left_ms(1000 + 3 * BedEta::window_ms, 27, 60) == BedEta::unknown);
    }
    SECTION("the clock wraps around") {
        BedEta e;
        e.left_ms(UINT32_MAX - 999, 25, 60);
        const uint32_t l = e.left_ms(BedEta::window_ms - 1000, 28.2f, 60);
        CHECK(l > 79'000);
        CHECK(l < 80'000);
    }
}

TEST_CASE("quick start: the nozzle is cleaned while the bed finishes heating") {
    // Plateau qui ralentit en approchant de 60 °C, lu toutes les 100 ms à 0,1 °C près
    const auto bed_at = [](float s) { return 60.f - 35.f * std::exp(-s / 45.f) + 1.5f * (1 - std::exp(-s / 45.f)); };
    float ready_s = 0;
    while (bed_at(ready_s) < 59) {
        ready_s += 0.1f;
    }
    BedEta eta;
    float start_s = 0;
    while (eta.left_ms(uint32_t(start_s * 1000), std::round(bed_at(start_s) * 10) / 10, 60) > clean_lead_ms) {
        start_s += 0.1f;
    }
    CHECK(start_s < ready_s); // pendant la chauffe
    CHECK(ready_s - start_s <= clean_lead_ms / 1000.f + 25); // la vitesse baisse : un peu tôt, jamais de beaucoup
}

TEST_CASE("quick start: the first T goes ahead of the heat-up only with an empty extruder") {
    using fm::Sensor;
    const fm::NozzleView empty { .mmu_configured = true, .mmu_active = true, .extruder = Sensor::none };
    CHECK(fm::surely_empty(empty));
    CHECK(fm::start_load(3, fm::no_slot, fm::no_slot, false, false) == fm::StartLoad::load);

    SECTION("the same spool, kept in the nozzle") {
        fm::NozzleView v = empty;
        v.prusa_slot = v.changing_slot = 3;
        v.finda = true;
        v.extruder = Sensor::has;
        CHECK_FALSE(fm::surely_empty(v));
        CHECK(fm::start_load(3, 3, 3, true, true) == fm::StartLoad::keep);
    }
    SECTION("another spool, to unload first") {
        fm::NozzleView v = empty;
        v.prusa_slot = 1;
        v.finda = true;
        v.extruder = Sensor::has;
        CHECK_FALSE(fm::surely_empty(v));
        CHECK(fm::start_load(3, 1, fm::no_slot, true, true) == fm::StartLoad::unload_first);
    }
    SECTION("any doubt: the temperature first") {
        for (const bool finda : { false, true }) {
            for (const Sensor head : { Sensor::unknown, Sensor::has, Sensor::none }) {
                for (const uint8_t slot : { fm::no_slot, uint8_t(0), uint8_t(4) }) {
                    for (const uint8_t changing : { fm::no_slot, uint8_t(2) }) {
                        const fm::NozzleView v { true, true, slot, changing, finda, head };
                        if (fm::surely_empty(v)) { // alors le T n'a vraiment rien à décharger
                            CHECK(fm::start_load(3, slot, changing, finda, head == Sensor::has) == fm::StartLoad::load);
                        }
                    }
                }
            }
        }
        fm::NozzleView v = empty;
        v.extruder = Sensor::unknown; // capteur de la tête coupé
        CHECK_FALSE(fm::surely_empty(v));
        v = empty;
        v.mmu_active = false; // MMU qui ne répond pas
        CHECK_FALSE(fm::surely_empty(v));
        v = empty;
        v.changing_slot = 2; // changement d'outil interrompu
        CHECK_FALSE(fm::surely_empty(v));
    }
}
