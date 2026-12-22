// OneDrop3D (audit du 22/12, n° 57, 60, 143, 144 et 149) : l'alerte ou la raison que l'en-tête dit à la place de son titre.
#include <gui/od3d/notice_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdio>
#include <string>

using od3d::Notices;
using Band = Notices::Band;

namespace {

/// Un en-tête, un tour toutes les 100 ms
struct Header {
    Notices notices;
    Notices::Now now { .ms = 0xFFFF'F000u }; // l'heure de 32 bits repasse par 0 pendant l'essai
    bool fits = true;

    void say(const char *text, bool is_reason = false, bool print_end = false) {
        if (Notices::Text *const to = notices.say(now.ms, is_reason, print_end)) {
            snprintf(to->data(), to->size(), "%s", text);
        }
    }

    /// Ce qu'il montre au bout de ms
    std::string after(uint32_t ms) {
        std::string shown;
        for (uint32_t t = 0; t < ms; t += 100) {
            now.ms += 100;
            const Notices::Text *const text = notices.step(now, [this](const Notices::Text &) { return fits; });
            shown = text ? text->data() : "";
        }
        return shown;
    }
};

} // namespace

TEST_CASE("notice: an alert is shown 8 s, once") {
    Header h;
    h.say("low");
    CHECK(h.after(100) == "low");
    CHECK(h.after(7'000) == "low");
    CHECK(h.after(1'500).empty());
    CHECK(h.after(60'000).empty());
}

TEST_CASE("notice: the 8 s of an alert only count while it can be seen") {
    Header h;
    h.say("low");
    CHECK(h.after(1'000) == "low");
    SECTION("a status band covers it") {
        h.now.band = GENERATE(Band::busy, Band::busy_sheet, Band::waiting);
        CHECK(h.after(60'000).empty());
        h.now.band = Band::none;
    }
    SECTION("the display is off") {
        h.now.lit = false;
        h.after(60'000);
        h.now.lit = true;
    }
    SECTION("the title is too narrow") {
        h.fits = false;
        CHECK(h.after(60'000).empty());
        h.fits = true;
    }
    SECTION("the header is not on the screen") {
        h.now.ms += 60'000;
    }
    CHECK(h.after(6'000) == "low");
    CHECK(h.after(2'000).empty());
}

TEST_CASE("notice: a reason answers a touch, now or never") {
    Header h;
    SECTION("over a failure or a question") {
        h.now.band = Band::waiting;
        h.say("insert the USB drive", true);
        CHECK(h.after(100) == "insert the USB drive");
        CHECK(h.after(8'000).empty());
    }
    SECTION("over a step whose sheet repeats it") {
        h.now.band = Band::busy_sheet;
        h.say("cannot be cancelled", true);
        CHECK(h.after(100) == "cannot be cancelled");
    }
    SECTION("dropped by a step in progress: the band already tells") {
        h.now.band = Band::busy;
        h.say("printer busy", true);
        CHECK(h.after(100).empty());
        h.now.band = Band::none;
        CHECK(h.after(100).empty());
    }
    SECTION("dropped when it does not fit") {
        h.fits = false;
        h.say("printer busy", true);
        CHECK(h.after(100).empty());
        h.fits = true;
        CHECK(h.after(100).empty());
    }
    SECTION("dropped when no header was there to say it") {
        h.say("printer busy", true);
        h.now.ms += 60'000;
        CHECK(h.after(100).empty());
    }
    SECTION("the display goes off: it does not come back with it") {
        h.say("printer busy", true);
        CHECK(h.after(100) == "printer busy");
        h.now.lit = false;
        h.after(10'000);
        h.now.lit = true;
        CHECK(h.after(100).empty());
    }
}

TEST_CASE("notice: a reason never replaces an alert") {
    Header h;
    h.say("low");
    SECTION("on the screen: the alert stays") {
        CHECK(h.after(1'000) == "low");
        h.say("printer busy", true);
        CHECK(h.after(6'000) == "low");
        CHECK(h.after(10'000).empty());
    }
    SECTION("waiting under a failure: the reason is shown, the alert comes later") {
        h.now.band = Band::waiting;
        CHECK(h.after(2'000).empty());
        h.say("printer busy", true);
        CHECK(h.after(1'000) == "printer busy");
        h.now.band = Band::none;
        CHECK(h.after(6'000) == "printer busy");
        CHECK(h.after(2'000) == "low");
        CHECK(h.after(6'000) == "low");
        CHECK(h.after(2'000).empty());
    }
}

TEST_CASE("notice: an alert waits for the end of the reason on the screen") {
    Header h;
    h.say("printer busy", true);
    CHECK(h.after(1'000) == "printer busy");
    h.say("low");
    CHECK(h.after(6'000) == "printer busy");
    CHECK(h.after(2'000) == "low");
    CHECK(h.after(6'000) == "low");
    CHECK(h.after(2'000).empty());
}

TEST_CASE("notice: the end of a print is forgotten when another one starts") {
    Header h;
    h.now.band = Band::waiting; // l'échec qui l'a arrêtée cache l'alerte
    h.say("print stopped", false, true);
    CHECK(h.after(1'000).empty());
    SECTION("another print") {
        h.now.printing = true;
        h.after(1'000);
        h.now.band = Band::none;
        CHECK(h.after(100).empty());
    }
    SECTION("no other print") {
        h.now.band = Band::none;
        CHECK(h.after(100) == "print stopped");
    }
    SECTION("an alert of the new print stays") {
        h.now.printing = true;
        h.say("low");
        h.after(1'000);
        h.now.band = Band::none;
        CHECK(h.after(100) == "low");
    }
}
