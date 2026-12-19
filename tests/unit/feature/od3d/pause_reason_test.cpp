// OneDrop3D (17/12) : la raison d'une pause (feature/od3d/pause_reason_math_od3d.hpp) : une seule par pause, gardée tant
// qu'elle dure, et un mot aussi quand une reprise est abandonnée ou que le MMU ne répond plus.
#include <feature/od3d/pause_reason_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::pause_reason;

namespace {

/// Le suivi, un tour à la fois ; compte les lectures des causes (une par pause, jamais à chaque tour)
struct Print {
    Tracker tracker;
    uint32_t now_ms = 1000;
    int asked = 0;

    bool step(Stage stage, Causes causes = {}, bool mmu_silent = false, uint32_t after_ms = 10) {
        now_ms += after_ms;
        return tracker.step(stage, mmu_silent, now_ms, [&] {
            ++asked;
            return causes;
        });
    }
};

} // namespace

TEST_CASE("pause_reason : chaque cause a sa raison", "[od3d][pause_reason]") {
    CHECK(cause_of({}) == Reason::unknown);
    CHECK(cause_of({ .command = true }) == Reason::file);
    CHECK(cause_of({ .button = true }) == Reason::button);
    CHECK(cause_of({ .remote = true }) == Reason::remote);
    CHECK(cause_of({ .media = Reason::damaged }) == Reason::damaged);
    CHECK(cause_of({ .fault = Reason::fan }) == Reason::fan);
}

TEST_CASE("pause_reason : ce qui vient d'arriver passe avant ce qui traîne", "[od3d][pause_reason]") {
    // Une alerte de ventilateur pas encore refermée n'explique pas une pause demandée
    CHECK(cause_of({ .button = true, .fault = Reason::fan }) == Reason::button);
    CHECK(cause_of({ .command = true, .fault = Reason::temperature }) == Reason::file);
    // Une demande restée sans effet n'explique pas une clé illisible ni un choc
    CHECK(cause_of({ .button = true, .media = Reason::usb }) == Reason::usb);
    CHECK(cause_of({ .collision = true, .remote = true }) == Reason::collision);
}

TEST_CASE("pause_reason : gardée toute la pause, une seule ligne au journal", "[od3d][pause_reason]") {
    Print p;
    CHECK_FALSE(p.step(Stage::running));
    CHECK(p.step(Stage::paused, { .collision = true }));
    CHECK_FALSE(p.step(Stage::paused)); // la cause a disparu, la raison reste
    CHECK_FALSE(p.step(Stage::paused, { .button = true }));
    CHECK(p.tracker.reason() == Reason::collision);
    CHECK(p.asked == 1);
    CHECK_FALSE(p.step(Stage::resuming));
    CHECK(p.tracker.reason() == Reason::none);
    CHECK_FALSE(p.step(Stage::running));
    CHECK(p.step(Stage::paused, { .collision = true })); // la même raison, une autre pause
}

TEST_CASE("pause_reason : une reprise abandonnée le dit", "[od3d][pause_reason]") {
    Print p;
    p.step(Stage::running);
    p.step(Stage::paused, { .button = true });
    p.step(Stage::resuming);
    CHECK(p.step(Stage::paused));
    CHECK(p.tracker.reason() == Reason::not_resumed);
    p.step(Stage::resuming);
    CHECK(p.step(Stage::paused, { .media = Reason::usb }));
    CHECK(p.tracker.reason() == Reason::usb);
    p.step(Stage::resuming);
    CHECK(p.step(Stage::paused, { .fault = Reason::fan }));
    CHECK(p.tracker.reason() == Reason::fan);
}

TEST_CASE("pause_reason : choc, fin de bobine, coupure", "[od3d][pause_reason]") {
    Print p;
    p.step(Stage::running);
    p.step(Stage::recovering);
    CHECK_FALSE(p.step(Stage::paused)); // Prusa y passe le temps de repartir
    CHECK(p.tracker.reason() == Reason::none);
    p.step(Stage::resuming);
    p.step(Stage::running);
    p.step(Stage::recovering);
    p.step(Stage::crash_choice);
    CHECK(p.step(Stage::paused));
    CHECK(p.tracker.reason() == Reason::crash);
    p.step(Stage::off);
    CHECK(p.tracker.reason() == Reason::none);
    p.step(Stage::power);
    CHECK(p.step(Stage::paused));
    CHECK(p.tracker.reason() == Reason::power);
}

TEST_CASE("pause_reason : le MMU ne répond plus pendant un changement de bobine", "[od3d][pause_reason]") {
    Print p;
    p.step(Stage::running);
    CHECK_FALSE(p.step(Stage::running, {}, true));
    CHECK_FALSE(p.step(Stage::running, {}, true, Tracker::mmu_silent_ms - 20)); // courte : rattrapée
    CHECK_FALSE(p.step(Stage::running));
    CHECK_FALSE(p.step(Stage::running, {}, true));
    CHECK(p.step(Stage::running, {}, true, Tracker::mmu_silent_ms));
    CHECK(p.tracker.reason() == Reason::mmu_silent);
    CHECK_FALSE(p.step(Stage::running, {}, true, 5000));
    CHECK_FALSE(p.step(Stage::running)); // il répond : plus rien à l'écran
    CHECK(p.tracker.reason() == Reason::none);
    CHECK(p.asked == 0);
}

TEST_CASE("pause_reason : seulement la lecture de la clé retient l'écriture du journal", "[od3d][pause_reason]") {
    CHECK(is_media(Reason::usb));
    CHECK(is_media(Reason::damaged));
    CHECK(is_media(Reason::not_downloaded));
    CHECK_FALSE(is_media(Reason::collision));
    CHECK_FALSE(is_media(Reason::none));
}
