// OneDrop3D : mise à jour automatique (update_math_od3d.hpp)
#include <feature/od3d/update_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <string>

using namespace od3d::update;

namespace {
const std::string sha = "00ff10" + std::string(58, 'a');
const std::string good = "OD3D-MAJ 1 coreone 18400 5371492 " + sha + " 9.2.1.57";
const std::string sig = "\nMEUCIQ==\n";
constexpr uint32_t minute = 60'000;
} // namespace

TEST_CASE("update: a good manifest is read") {
    const std::string text = good + sig;
    const auto m = parse(text, "coreone");
    REQUIRE(m);
    CHECK(m->build == 18400);
    CHECK(m->release == 57);
    CHECK(m->size == 5371492);
    CHECK(m->sha256[0] == 0x00);
    CHECK(m->sha256[1] == 0xff);
    CHECK(m->sha256[31] == 0xaa);
    CHECK(std::string(m->version.data()) == "9.2.1.57");
    CHECK(m->signed_text == good);
    CHECK(m->signature == "MEUCIQ==");
}

TEST_CASE("update: another model or a damaged manifest is refused") {
    CHECK_FALSE(parse(good + sig, "coreonel"));
    CHECK_FALSE(parse(good + sig, "core"));
    CHECK_FALSE(parse(good, "coreone")); // pas de signature
    CHECK_FALSE(parse(good + "\n", "coreone"));
    CHECK_FALSE(parse(good + " suite" + sig, "coreone"));
    CHECK_FALSE(parse("", "coreone"));
    CHECK_FALSE(parse("<html>\n</html>\n", "coreone"));
    for (const std::string &bad : { "OD3D-MAJ 2 coreone 18400 5371492 " + sha + " 9.2.1.57", "OD3D-MAJ 1 coreone -1 5371492 " + sha + " 9.2.1.57",
             "OD3D-MAJ 1 coreone 18400x 5371492 " + sha + " 9.2.1.57", "OD3D-MAJ 1 coreone 99999999999 5371492 " + sha + " 9.2.1.57",
             "OD3D-MAJ 1 coreone 18400 500 " + sha + " 9.2.1.57", "OD3D-MAJ 1 coreone 18400 99999999 " + sha + " 9.2.1.57",
             "OD3D-MAJ 1 coreone 18400 5371492 " + sha.substr(1) + " 9.2.1.57", "OD3D-MAJ 1 coreone 18400 5371492 zz" + sha.substr(2) + " 9.2.1.57",
             "OD3D-MAJ 1 coreone 18400 5371492 " + sha + " 9.2.1.57.00000000", "OD3D-MAJ 1 coreone 18400 5371492 " + sha + " 9.2%n" }) {
        CAPTURE(bad);
        CHECK_FALSE(parse(bad + sig, "coreone"));
    }
}

TEST_CASE("update: checks at startup, every 40 minutes and when the printer wakes up") {
    Schedule s;
    CHECK(s.due(5'000, false));
    CHECK_FALSE(s.due(39 * minute, false));
    CHECK(s.due(40 * minute + 5'000, false));
    CHECK_FALSE(s.due(50 * minute, true));
    CHECK(s.due(51 * minute, false)); // sortie de veille
    CHECK_FALSE(s.due(51 * minute + 1'000, true));
    CHECK_FALSE(s.due(51 * minute + 2'000, false)); // réveillée deux fois de suite
    CHECK(s.due(91 * minute, true)); // endormie : toutes les 40 minutes aussi
}

TEST_CASE("update: a failed check is retried after two minutes, through the tick wrap-around") {
    Schedule s;
    const uint32_t start = UINT32_MAX - 1'000;
    CHECK(s.due(start, false));
    s.failed();
    CHECK_FALSE(s.due(start + minute, false));
    CHECK(s.due(start + 2 * minute, false));
    CHECK_FALSE(s.due(start + 4 * minute, false));
}

TEST_CASE("update: three quick retries, then back to 40 minutes; a success gives them back") {
    Schedule s;
    uint32_t now = 1'000;
    CHECK(s.due(now, false));
    for (int i = 0; i < 3; ++i) {
        s.failed();
        now += 2 * minute;
        CHECK(s.due(now, false));
    }
    s.failed();
    CHECK_FALSE(s.due(now + 39 * minute, false));
    CHECK(s.due(now + 40 * minute, false));
    s.succeeded();
    s.failed();
    CHECK(s.due(now + 42 * minute, false));
}

TEST_CASE("update: published versions are compared by their number, trial builds by their commit count") {
    CHECK(release_of("9.2.1+18367.OD3D.56") == 56);
    CHECK(release_of("9.2.1+18377.OD3D") == 0); // version d'essai
    CHECK(release_of("9.2.1") == 0);
    CHECK(release_of("9.2.1+18367.OD3D.56x") == 0);
    Manifest m;
    m.release = 57;
    m.build = 18300; // branche plus courte
    CHECK(newer(m, 56, 18367));
    CHECK_FALSE(newer(m, 57, 18300));
    CHECK_FALSE(newer(m, 58, 18200));
    CHECK_FALSE(newer(m, 0, 18377));
    CHECK(newer(m, 0, 18299));
}

TEST_CASE("update: installs alone only when nobody uses a cold printer, once per version") {
    Printer p { .ready = true, .asleep = false, .quiet_for_ms = 10 * minute, .nozzle_c = 28, .heatbreak_c = 33, .bed_c = 27 };
    CHECK(may_install(p, 57, 56, 56));
    CHECK_FALSE(may_install(p, 57, 56, 57)); // déjà tentée, ou quittée à la main : pas de redémarrages sans fin
    CHECK(may_install(p, 58, 56, 57));
    CHECK_FALSE(may_install(p, 57, 0, 0)); // version d'essai : jamais seule
    p.quiet_for_ms = 9 * minute;
    CHECK_FALSE(may_install(p, 57, 56, 56));
    p.asleep = true;
    CHECK(may_install(p, 57, 56, 56));
    p.door_open = true;
    CHECK_FALSE(may_install(p, 57, 56, 56));
    p.door_open = false;
    p.ready = false;
    CHECK_FALSE(may_install(p, 57, 56, 56));
    p.ready = true;
    for (float Printer::*t : { &Printer::nozzle_c, &Printer::heatbreak_c, &Printer::bed_c }) {
        Printer hot = p;
        hot.*t = 44;
        CHECK_FALSE(may_install(hot, 57, 56, 56));
        hot.*t = NAN;
        CHECK_FALSE(may_install(hot, 57, 56, 56));
    }
}
