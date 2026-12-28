// OneDrop3D (19/12) : températures choisies à la main pendant une impression à plusieurs bobines. Un petit lecteur rejoue
// les M104 et les T d'un vrai fichier (PrusaSlicer 3.0.0-alpha15, CORE One MMU3) et rend la consigne vraiment en place.
#include <feature/od3d/hand_temps_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

using namespace od3d::hand_temps;

namespace {

/// Comme hand_temps_od3d.cpp : on_order() à chaque M104, current() après chaque T si une valeur est choisie à la main
struct Player {
    std::vector<Demand> used;
    Follower f {};
    Temps hand {};
    bool printing = false;
    int target = 0;

    std::vector<int> play(const std::string &gcode) {
        std::vector<int> out;
        std::string line;
        for (std::istringstream in(gcode); std::getline(in, line);) {
            if (line.starts_with("M104 S")) {
                const auto s = int16_t(std::atoi(line.c_str() + 6));
                target = s > 0 ? f.on_order(s, s, printing, used, hand) : s;
            } else if (line.starts_with("T")) {
                f.on_tool(uint8_t(line[1] - '0'));
                if (const int16_t t = f.current(hand); hand != Temps {} && t > 0) {
                    target = t;
                }
            } else if (line.starts_with("G1")) {
                printing = true;
                continue;
            } else {
                continue;
            }
            out.push_back(target);
        }
        return out;
    }
};

// Le fichier du 19/12 : PLA à 225 sur les outils 3 et 4, ramming à 205
const std::string start = "M104 S170\nM104 S225\nT3\nG1 X1 E1\n";
const std::string to_4 = "M104 S205\nM104 S225\nT4\nG1 X1 E1\n";
const std::string to_3 = "M104 S205\nM104 S225\nT3\nG1 X1 E1\n";
constexpr Demand t3 { 225, 225, 0, 3 }, t4 { 225, 225, 0, 4 };

Player two_pla() {
    Player p { .used = { t3, t4 } };
    p.f.tool = 3; // premier T du fichier
    return p;
}

} // namespace

TEST_CASE("hand temps: untouched, the file decides") {
    Player p = two_pla();
    CHECK(p.play(start + to_4 + to_3 + "M104 S0\n") == std::vector<int> { 170, 225, 225, 205, 225, 225, 205, 225, 225, 0 });
    CHECK(p.f.rammed[3] == 205);
    CHECK(p.f.rammed[4] == 205);
}

TEST_CASE("hand temps: each spool and its ramming keep the chosen value") {
    Player p = two_pla();
    p.play(start);
    p.hand[print][3] = 215;
    p.hand[print][4] = 210;
    p.hand[ramming][3] = 190;
    const std::vector<int> round { 190, 210, 210, 205, 215, 215 };
    CHECK(p.f.current(p.hand) == 215); // tout de suite, sans attendre le prochain changement
    CHECK(p.play(to_4 + to_3) == round);
    CHECK(p.play(to_4 + to_3) == round); // et à chaque changement
    p.hand = {};
    CHECK(p.f.current(p.hand) == 225); // remise à celle du fichier
    CHECK(p.play(to_4) == std::vector<int> { 205, 225, 225 });
}

TEST_CASE("hand temps: chosen during the heat-up, the probing keeps its temperature") {
    Player p = two_pla();
    p.hand[print][3] = 215;
    p.hand[ramming][3] = 190;
    CHECK(p.f.current(p.hand) == 0); // rien à poser avant la chauffe d'impression
    CHECK(p.play(start) == std::vector<int> { 170, 215, 215 });
}

TEST_CASE("hand temps: a .bgcode whose first layer reads as the probing temperature") {
    Player p { .used = { { 225, 170, 0, 3 }, { 225, 170, 0, 4 } } };
    p.f.tool = 3;
    p.hand[print][3] = 215;
    CHECK(p.play(start) == std::vector<int> { 170, 215, 215 });
}

TEST_CASE("hand temps: the first layer ends on the spool in place") {
    Player p { .used = { { 225, 230, 0, 0 }, { 225, 230, 0, 1 } } };
    p.f.tool = 0;
    p.hand[print][1] = 210;
    CHECK(p.play("M104 S230\nT0\nG1 X1 E1\nM104 S210\nM104 S230\nT1\nG1 X1 E1\nM104 S225\n") == std::vector<int> { 230, 230, 210, 210, 210, 210 });
    CHECK(p.play("M104 S205\nM104 S225\nT0\n") == std::vector<int> { 205, 225, 225 });
}

TEST_CASE("hand temps: three spools at the same temperature, the T tells which one comes") {
    Player p { .used = { { 225, 225, 0, 0 }, { 225, 225, 0, 1 }, { 225, 225, 0, 2 } } };
    p.f.tool = 0;
    p.hand[print][1] = 210;
    CHECK(p.play("M104 S225\nT0\nG1 X1 E1\nM104 S205\nM104 S225\nT2\n").back() == 225);
    CHECK(p.play("M104 S205\nM104 S225\nT1\n").back() == 210);
    CHECK(p.play("M104 S205\nM104 S225\nT0\n").back() == 225);
}

TEST_CASE("hand temps: PETG rammed at the printing temperature of the PLA") {
    Player p { .used = { { 240, 240, 0, 0 }, { 220, 220, 0, 1 } } };
    p.f.tool = 0;
    p.hand[print][1] = 205;
    p.hand[ramming][0] = 215;
    CHECK(p.play("M104 S240\nT0\nG1 X1 E1\nM104 S220\nM104 S220\nT1\n") == std::vector<int> { 240, 240, 215, 205, 205 });
    CHECK(p.play("M104 S200\nM104 S240\nT0\n") == std::vector<int> { 200, 240, 240 });
    // Sans ramming refroidi (réglage du trancheur à 0) : une seule consigne avant le T, qui remet la bonne
    p.hand = {};
    p.hand[print][0] = 235;
    CHECK(p.play("M104 S220\nT1\n").back() == 220);
    CHECK(p.play("M104 S240\nT0\n").back() == 235);
}

TEST_CASE("hand temps: same temperature and no cold ramming, the file writes no M104 at all") {
    Player p = two_pla();
    p.hand[print][3] = 215;
    CHECK(p.play(start + "T4\nG1 X1 E1\nT3\n") == std::vector<int> { 170, 215, 215, 225, 215 });
}

TEST_CASE("hand temps: without the slicer's temperatures the file decides") {
    Player p { .used = { { 0, 0, 0, 3 }, { 0, 0, 0, 4 } } };
    p.f.tool = 3;
    CHECK(p.play(start + to_4) == std::vector<int> { 170, 225, 225, 205, 225, 225 });
}

TEST_CASE("od3d hand temps: a file with one spool (28/12)") {
    Follower f { .tool = 0 };
    Temps hand {};
    CHECK(f.on_single(170, 170, hand) == 170); // palpage
    CHECK(f.current(hand) == 0); // la chauffe d'impression n'a pas commencé
    CHECK(f.on_single(230, 230, hand) == 230);
    hand[print][0] = 215;
    CHECK(f.on_single(225, 225, hand) == 215); // 2e couche : la main reste
    CHECK(f.current(hand) == 215);
    CHECK(f.on_single(100, 100, hand) == 100); // attente
    CHECK(f.on_single(0, 0, hand) == 0); // fin
    hand[print][0] = 0; // « Fichier »
    CHECK(f.current(hand) == 225);
    Follower none;
    CHECK(none.on_single(230, 230, hand) == 230);
}

TEST_CASE("od3d hand temps: bed and probing, the hand has the last word (28/12)") {
    CHECK(shared_order(60, 0) == 60);
    CHECK(shared_order(60, 50) == 50);
    CHECK(shared_order(115, 60) == 60);
    CHECK(shared_order(0, 60) == 0); // éteint à la fin : il le reste
}
