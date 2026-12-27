// OneDrop3D (08/12) : sons de l'interface (tables, lecteur, réglage) et vérification de l'image de démarrage.
#include <feature/od3d/boot_image_od3d.hpp>
#include <feature/od3d/ui_sounds_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace od3d;

namespace us = ui_sounds;
namespace bi = boot_image;

TEST_CASE("ui_sounds: every cue is short, audible and ends on a note") {
    for (uint8_t c = 0; c < uint8_t(us::Cue::count); ++c) {
        const auto seq = us::notes(us::Cue(c));
        REQUIRE(!seq.empty());
        uint32_t total = 0;
        for (const us::Note &n : seq) {
            CHECK((n.hz == 0 || (n.hz >= 300 && n.hz <= 3000)));
            CHECK(n.ms > 0);
            CHECK(us::tone_ms(n) <= n.ms);
            total += n.ms;
        }
        CHECK(total <= 1000); // jamais plus d'une seconde : l'interface n'attend pas, mais l'oreille non plus
        CHECK(seq.back().hz != 0);
    }
    CHECK(us::notes(us::Cue::tap).size() == 1);
}

TEST_CASE("ui_sounds: the player plays each note for its length, then stops") {
    us::Player p;
    CHECK(!p.busy());
    CHECK(!p.tick());
    p.start(us::Cue::confirm);
    const auto seq = us::notes(us::Cue::confirm);
    std::vector<std::pair<uint32_t, uint16_t>> started; // (ms, hz)
    uint32_t ms = 0;
    for (; p.busy() && ms < 5000; ++ms) {
        if (const auto n = p.tick()) {
            started.emplace_back(ms, n->hz);
        }
    }
    REQUIRE(started.size() == seq.size());
    CHECK(started[0] == std::pair<uint32_t, uint16_t>(0, seq[0].hz));
    CHECK(started[1] == std::pair<uint32_t, uint16_t>(seq[0].ms, seq[1].hz));
    CHECK(ms == uint32_t(seq[0].ms + seq[1].ms) + 1); // le dernier tick constate la fin
    p.start(us::Cue::boot);
    CHECK(p.tick());
    p.stop();
    CHECK(!p.busy());
    CHECK(!p.tick());
}

TEST_CASE("ui_sounds: from one model to the next, each part one step higher, never two sounds at once") {
    const auto total = [](std::span<const us::Note> seq) {
        uint32_t ms = 0;
        for (const us::Note &n : seq) {
            CHECK((n.hz == 0 || (n.hz >= 300 && n.hz <= 3000)));
            ms += n.ms;
        }
        return ms;
    };
    // Les temps de la scène (screen_printer_model_od3d.cpp) : 600 ms, le trait, 900 ms par pièce, 2600 ms
    CHECK(total(us::notes(us::PassCue::start)) <= 600);
    CHECK(total(us::notes(us::PassCue::print)) == 2100);
    CHECK(total(us::notes(us::PassCue::ready)) <= 2600);
    uint16_t top = 0;
    for (uint8_t i = 0; i < us::pass_parts; ++i) {
        const auto seq = us::notes(us::PassCue(uint8_t(us::PassCue::part) + i));
        CHECK(total(seq) <= 900);
        CHECK(seq.back().hz > top);
        top = seq.back().hz;
    }
    // Une pièce de trop, un thème : rien ne sort du tableau, rien ne se confond avec un autre son
    CHECK(us::notes(us::PassCue(uint8_t(us::PassCue::part) + us::pass_parts)).data() == us::notes(us::PassCue(uint8_t(us::PassCue::part) + us::pass_parts - 1)).data());
    STATIC_CHECK(uint8_t(us::Cue::count) < uint8_t(us::PassCue::start));
    STATIC_CHECK(uint8_t(us::PassCue::part) + us::pass_parts <= uint8_t(us::PassCue::ready));
    STATIC_CHECK(uint8_t(us::PassCue::ready) < uint8_t(us::ErrorCue::crash));
}

TEST_CASE("ui_sounds: error screen sounds, two notes three times, and a single reminder") {
    us::Player p;
    p.start(us::notes(us::ErrorCue::crash));
    std::vector<uint16_t> heard;
    uint32_t ms = 0;
    for (; p.busy() && ms < 5000; ++ms) {
        if (const auto n = p.tick(); n && n->hz) {
            heard.push_back(n->hz);
        }
    }
    CHECK(heard == std::vector<uint16_t> { 880, 587, 880, 587, 880, 587 });
    CHECK(ms < 2500);
    CHECK(us::notes(us::ErrorCue::reminder).size() == 1);
    // Les demandes passées à l'interruption ne se confondent pas avec un moment sonore, ni avec « rien » et « arrêt »
    CHECK(uint8_t(us::ErrorCue::crash) > uint8_t(us::Cue::count));
    CHECK(uint8_t(us::ErrorCue::reminder) < 0xfe);
}

TEST_CASE("ui_sounds: setting byte, soft and no click by default") {
    CHECK(us::level(us::default_setting) == us::Level::soft);
    CHECK(!us::click(us::default_setting));
    uint8_t s = us::with_click(us::default_setting, true);
    CHECK(us::click(s));
    CHECK(us::level(s) == us::Level::soft);
    s = us::with_level(s, us::Level::off);
    CHECK(us::level(s) == us::Level::off);
    CHECK(us::click(s));
    CHECK(us::level(3) == us::Level::normal); // valeur inconnue : bornée
    CHECK(us::volume(us::Level::off) == 0.f);
    CHECK(us::volume(us::Level::soft) < us::volume(us::Level::normal));
}

TEST_CASE("ui_sounds: Listen plays at the chosen level, soft when muted") {
    CHECK(us::preview_level(us::with_level(0, us::Level::off)) == us::Level::soft);
    CHECK(us::preview_level(us::with_level(0, us::Level::soft)) == us::Level::soft);
    CHECK(us::preview_level(us::with_click(us::with_level(0, us::Level::normal), true)) == us::Level::normal);
}

namespace {

void be32(std::vector<std::byte> &v, uint32_t x) {
    for (int s = 24; s >= 0; s -= 8) {
        v.push_back(std::byte(x >> s));
    }
}

/// QOI d'une couleur unie : un point RGB puis des séries de 62
std::vector<std::byte> plain_qoi(uint32_t w, uint32_t h, uint32_t extra_pixels = 0) {
    std::vector<std::byte> v { std::byte('q'), std::byte('o'), std::byte('i'), std::byte('f') };
    be32(v, w);
    be32(v, h);
    v.push_back(std::byte(3));
    v.push_back(std::byte(0));
    v.insert(v.end(), { std::byte(0xfe), std::byte(10), std::byte(80), std::byte(40) });
    for (uint32_t left = w * h - 1 + extra_pixels; left;) {
        const uint32_t run = std::min<uint32_t>(left, 62);
        v.push_back(std::byte(0xc0 | (run - 1)));
        left -= run;
    }
    v.insert(v.end(), bi::end_marker.begin(), bi::end_marker.end());
    return v;
}

bi::Check check(const std::vector<std::byte> &file) {
    REQUIRE(file.size() >= bi::header_bytes);
    const bi::Check h = bi::check_header(std::span<const std::byte, bi::header_bytes>(file.data(), bi::header_bytes), file.size());
    if (h != bi::Check::ok) {
        return h;
    }
    size_t pos = bi::header_bytes;
    return bi::check_stream([&](std::span<std::byte> b) {
        const size_t n = std::min(b.size(), file.size() - pos);
        std::copy_n(file.begin() + pos, n, b.begin());
        pos += n;
        return n;
    });
}

} // namespace

TEST_CASE("boot_image: a complete 480 x 320 QOI is accepted") {
    CHECK(check(plain_qoi(480, 320)) == bi::Check::ok);
}

TEST_CASE("boot_image: wrong files are refused before anything is written") {
    CHECK(check(plain_qoi(320, 240)) == bi::Check::wrong_size);
    auto bad_magic = plain_qoi(480, 320);
    bad_magic[0] = std::byte('p');
    CHECK(check(bad_magic) == bi::Check::not_qoi);
    auto bad_channels = plain_qoi(480, 320);
    bad_channels[12] = std::byte(5);
    CHECK(check(bad_channels) == bi::Check::not_qoi);
    std::array<std::byte, bi::header_bytes> header {};
    std::copy_n(plain_qoi(480, 320).begin(), header.size(), header.begin());
    CHECK(bi::check_header(header, bi::max_bytes + 1) == bi::Check::too_big);
    CHECK(bi::check_header(header, 10) == bi::Check::not_qoi);
}

TEST_CASE("boot_image: truncated, overflowing or padded streams are corrupt") {
    auto truncated = plain_qoi(480, 320);
    truncated.resize(truncated.size() - 20); // fin des séries et marque de fin perdues
    CHECK(check(truncated) == bi::Check::corrupt);
    CHECK(check(plain_qoi(480, 320, 1)) == bi::Check::corrupt); // un point de trop
    auto padded = plain_qoi(480, 320);
    padded.push_back(std::byte(0));
    CHECK(check(padded) == bi::Check::corrupt);
    auto no_end = plain_qoi(480, 320);
    no_end.back() = std::byte(0);
    CHECK(check(no_end) == bi::Check::corrupt);
}
