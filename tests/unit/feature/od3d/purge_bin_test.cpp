// OneDrop3D (27/12) : bac de purge : le G-code de départ de Prusa suivi ligne par ligne, versé dans le bac
#include <feature/od3d/purge_bin_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

using namespace od3d::purge_bin;
using Do = StartPurge::Do;

namespace {

struct Pos {
    float x = 0, y = 0, z = 0;
    bool operator==(const Pos &) const = default;
};

/// La tête et le fichier, comme take_move() (purge_bin_od3d.cpp)
struct Machine {
    StartPurge start;
    Pos file { 100, 100, 2 }, head = file;
    float feedrate = 0, poured = 0, drawn = 0, lowest_at_bin = 100;
    std::vector<Do> done;
    static constexpr Pos bin(float z) { return { 140, spot_y, z }; }

    static std::optional<float> word(const std::string &line, char letter) {
        const size_t at = line.find(letter);
        return at == line.npos ? std::nullopt : std::optional(std::stof(line.substr(at + 1)));
    }

    Do run(const std::string &line) {
        feedrate = word(line, 'F').value_or(feedrate * 60) / 60;
        if (!start.at_bin()) {
            file = head;
        }
        const Pos to { word(line, 'X').value_or(file.x), word(line, 'Y').value_or(file.y), word(line, 'Z').value_or(file.z) };
        const float e = word(line, 'E').value_or(0);
        const bool there = head.x == bin(0).x && head.y == bin(0).y;
        const Do d = start.move(!(to == file), e, to.y, to.z, there);
        switch (d) {
        case Do::go:
            head = bin(to.z);
            break;
        case Do::hold:
            break;
        case Do::pour:
            poured += e;
            break;
        case Do::back:
        case Do::finish:
        case Do::nothing:
            if (to == file) {
                (start.at_bin() ? poured : drawn) += e;
            } else {
                drawn += e;
                head = to;
            }
            break;
        }
        file = to;
        lowest_at_bin = start.at_bin() ? std::min(lowest_at_bin, head.z) : lowest_at_bin;
        done.push_back(d);
        return d;
    }
};

/// Le départ de PrusaSlicer pour la CORE One MMU3, à partir de la fin du palpage
constexpr const char *prusa_mmu3[] = {
    "G0 X249 Y-2.5 Z15 F4800", "G1 E17 F1000", "G1 E2 F2400",
    "G0 E5 X235 Z0.2 F500", "G0 X145 E36 F500", "G0 X135 E4 F500", "G0 X125 E4 F650"
};

} // namespace

TEST_CASE("bac de purge : le départ de Prusa avec MMU3 tombe entier dans le bac") {
    Machine m;
    m.start.arm();
    for (const char *line : prusa_mmu3) {
        m.run(line);
        CHECK(m.head == Machine::bin(15)); // la buse ne descend jamais au ras du plateau pendant la purge
    }
    CHECK(m.poured == 17 + 2 + 5 + 36 + 4 + 4);
    CHECK(m.drawn == 0);
    CHECK(m.file == Pos { 125, -2.5f, 0.2f });
    // L'essuyage au ras de la plaque : la brosse d'abord, puis le fichier reprend la main
    CHECK(m.run("G0 X122 Z0.05 F8000") == Do::finish);
    CHECK(m.head == Pos { 122, -2.5f, 0.05f });
    CHECK_FALSE(m.start.active());
    CHECK(m.run("G0 X119 Z0.2 F8000") == Do::nothing);
    CHECK(m.run("G1 X80 Y90 F18000") == Do::nothing);
    CHECK(m.run("G1 X100 E1.2") == Do::nothing);
}

TEST_CASE("bac de purge : attente de la chambre devant le plateau, puis palpage") {
    Machine m;
    m.start.arm();
    CHECK(m.run("G1 Z10 F720") == Do::nothing);
    CHECK(m.run("G1 X242 Y-9 F4800") == Do::go); // ce qui coule en attendant tombe aussi dans le bac
    CHECK(m.run("G0 Z40 F10000") == Do::go);
    CHECK(m.head == Machine::bin(40));
    m.head = { 180, 20, 2 }; // G29 a emmené la tête
    for (const char *line : prusa_mmu3) {
        m.run(line);
    }
    CHECK(m.poured == 68);
    CHECK(m.start.at_bin());
}

TEST_CASE("bac de purge : un autre départ n'est pas changé") {
    Machine m;
    m.start.arm();
    SECTION("purge sur la plaque, Y positif") {
        CHECK(m.run("G1 X10 Y5 Z0.3 F6000") == Do::nothing);
        CHECK(m.run("G1 X100 E12 F900") == Do::nothing);
        CHECK_FALSE(m.start.active());
        CHECK(m.run("G0 X249 Y-2.5 Z15 F4800") == Do::nothing); // une tour de purge, plus tard dans la pièce
    }
    SECTION("purge tracée devant le plateau sans y attendre") {
        CHECK(m.run("G1 X200 Y-2 Z0.2 F6000") == Do::nothing);
        CHECK(m.run("G1 X100 E12 F900") == Do::nothing);
        CHECK_FALSE(m.start.active());
    }
    SECTION("place de la purge quittée sans purger") {
        CHECK(m.run("G0 X249 Y-2.5 Z15 F4800") == Do::go);
        CHECK(m.run("G1 Z0.3") == Do::hold);
        CHECK(m.head == Machine::bin(15));
        CHECK(m.run("G1 X50 Y50") == Do::back);
        CHECK_FALSE(m.start.active());
    }
    CHECK(m.poured == 0);
}

TEST_CASE("bac de purge : désarmé, rien ne change") {
    Machine m;
    for (const char *line : prusa_mmu3) {
        CHECK(m.run(line) == Do::nothing);
    }
    CHECK(m.poured == 0);
    CHECK(m.head == Pos { 125, -2.5f, 0.2f });
}

TEST_CASE("bac de purge : vitesse du filament et réglages") {
    CHECK(std::abs(pour_mm_s(36, 90, 500 / 60.f) - 3.333f) < 0.01f); // comme sur la plaque
    CHECK(pour_mm_s(5, 0, 8) == 6);
    CHECK(pour_mm_s(5, 1, 100) == 6);
    CHECK(clamped({ true, 200, 90 }) == Saved { true, x_max, retract_max });
    CHECK(clamped({ true, 0, 0 }) == Saved { true, x_min, retract_min });
}
