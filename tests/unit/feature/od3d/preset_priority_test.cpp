// OneDrop3D (17/12) : préréglages prioritaires sur le fichier. Un petit lecteur rejoue des G-codes de PrusaSlicer 3 pour la
// CORE One et le MMU3 (métadonnées, départ, changements d'outil, fin) et rend les consignes vraiment posées.
#include <feature/od3d/preset_priority_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <charconv>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

using namespace od3d::preset_priority;

namespace {

/// Préréglage de la matière de chaque outil, valeurs prioritaires seulement (0 : le fichier)
struct Preset {
    int16_t nozzle = 0, bed = 0;
    ChamberDemand chamber {};
};

struct Played {
    std::vector<int> nozzle, bed, chamber, chamber_wait;
};

float number(const std::string &line, char letter) {
    const size_t at = line.find(letter, 1);
    return at == std::string::npos ? -1 : std::strtof(line.c_str() + at + 1, nullptr);
}

/// Le chemin du firmware en petit : GCodeInfo (métadonnées, températures du départ, 1er T), puis les commandes une à une
Played play(const std::string &gcode, const std::vector<Preset> &presets, std::vector<int> used, bool alone = true) {
    std::array<FileTemps, 5> temps {};
    int16_t start_nozzle = 0, start_bed = 0, first_tool = -1;
    std::string line;
    int commands = 0;
    for (std::istringstream in(gcode); std::getline(in, line);) {
        if (const size_t eq = line.find(" = "); line.starts_with("; ") && eq != std::string::npos) {
            if (const auto field = temp_field(std::string_view(line).substr(2, eq - 2))) {
                std::istringstream items(line.substr(eq + 3));
                std::string item;
                for (size_t i = 0; i < temps.size() && std::getline(items, item, ','); ++i) {
                    temps[i].*field = int16_t(std::atoi(item.c_str()));
                }
            }
        } else if (line.starts_with(';') || line.empty() || ++commands > 200) {
            continue;
        } else if (line.starts_with("M104") || line.starts_with("M109")) {
            start_nozzle = std::max<int16_t>(start_nozzle, int16_t(number(line, 'S')));
        } else if ((line.starts_with("M140") || line.starts_with("M190")) && number(line, 'S') >= 0) {
            start_bed = int16_t(number(line, 'S'));
        } else if (line[0] == 'T' && first_tool < 0) {
            first_tool = int16_t(line[1] - '0');
        }
    }
    const auto demands = [&](bool bed) {
        const int start = first_tool >= 0 ? first_tool : used.front();
        std::vector<Demand> d;
        for (const int t : used) {
            const FileTemps &f = temps[t], &s = temps[start];
            d.push_back(bed ? Demand { f.bed, first_layer(f.first_bed, f.bed, start_bed, s.bed), presets[t].bed }
                            : Demand { f.nozzle, first_layer(f.first_nozzle, f.nozzle, start_nozzle, s.nozzle), presets[t].nozzle });
        }
        return d;
    };
    std::vector<ChamberDemand> chambers;
    for (const int t : used) {
        chambers.push_back(presets[t].chamber);
    }
    const int16_t chamber = chamber_target(chambers);

    Played out;
    TowerGuard tower;
    bool printing = false;
    int bed_now = 0;
    for (std::istringstream in(gcode); std::getline(in, line);) {
        if (line.starts_with("G1 X") && line.find(" E") != std::string::npos) {
            printing = true;
        } else if (line.starts_with("M104") || (line.starts_with("M109") && number(line, 'S') >= 0)) {
            const auto s = int16_t(number(line, 'S'));
            const auto d = demands(false);
            const bool may = s > 0 && (d.size() != 1 || tower.allows(s, d[0], printing, alone));
            out.nozzle.push_back(may ? target(s, d).value_or(s) : s);
        } else if (line.starts_with("M140") || line.starts_with("M190")) {
            const auto s = int16_t(std::max(number(line, 'S'), number(line, 'R')));
            bed_now = target(s, demands(true)).value_or(s);
            out.bed.push_back(bed_now);
        } else if (line.starts_with("M141") || line.starts_with("M191")) {
            const auto s = int16_t(number(line, 'S'));
            const auto order = chamber > 0 ? chamber_order(s, chamber, line.starts_with("M191"), false, 25, bed_now > 0) : std::nullopt;
            out.chamber.push_back(order ? order->target : s);
            if (line.starts_with("M191")) {
                out.chamber_wait.push_back(order ? order->wait : s);
            }
        }
    }
    return out;
}

// Fichier réel (PrusaSlicer 3.0.0-alpha15, CORE One MMU3, PLA sur les emplacements 4 et 5), réduit à ses températures :
// palpage à 170, pointe formée à 210, puis la température de l'outil suivant avant son T
const std::string pla_mmu = R"(
M862.3 P "COREONE" ; printer model check
M140 S60 ; set bed temp
M109 R170 ; wait for temp
G28 ; home all without mesh bed level
M141 S20 ; set nominal chamber temp
M104 T3 S170
M190 S60 ; wait for bed temp
M109 T3 R170 ; wait for MBL temp
M104 S230
M109 S230
T3
G1 X129.559 Y112.54 E.7
M104 S210
M104 S230
T4
G1 X180.5 Y153.75 E.5
M104 S210
M104 S230
T3
G1 X180.5 Y153.75 E.5
M140 S0 ; turn off heatbed
M141 S0 ; disable chamber control
M702 ; unload the current filament
M104 S0 ; turn off temperature
)";
const std::string pla_temps = R"(; bed_temperature = 60,60,60,60,60
; first_layer_bed_temperature = 60,60,60,60,60
; first_layer_temperature = 230,230,230,230,230
; temperature = 230,230,230,230,230
)";
constexpr Preset pla { .nozzle = 215, .bed = 55, .chamber = { .preset = 30, .max = 38 } };
constexpr Preset pla_untouched { .chamber = { .preset = 0, .max = 38 } };

} // namespace

TEST_CASE("priority: PLA on the MMU3, only the printing temperature changes") {
    const Played p = play(pla_mmu + pla_temps, { 5, pla }, { 3, 4 });
    CHECK(p.nozzle == std::vector<int> { 170, 215, 215, 210, 215, 210, 215, 0 }); // palpage, pointe et fin : le fichier
    CHECK(p.bed == std::vector<int> { 55, 55, 0 });
    CHECK(p.chamber == std::vector<int> { 30, 0 }); // S0 de la fin, plateau déjà coupé
}

TEST_CASE("priority: no box ticked, the file decides") {
    const Played p = play(pla_mmu + pla_temps, { 5, pla_untouched }, { 3, 4 });
    CHECK(p.nozzle == std::vector<int> { 170, 230, 230, 210, 230, 210, 230, 0 });
    CHECK(p.bed == std::vector<int> { 60, 60, 0 });
    CHECK(p.chamber == std::vector<int> { 20, 0 });
}

TEST_CASE("priority: a file without metadata keeps its nozzle and bed") {
    const Played p = play(pla_mmu, { 5, pla }, { 3, 4 });
    CHECK(p.nozzle == std::vector<int> { 170, 230, 230, 210, 230, 210, 230, 0 });
    CHECK(p.bed == std::vector<int> { 60, 60, 0 });
}

// Départ de PrusaSlicer, « Generic PETG » : 1re couche à 245, puis 240 ; plateau 85 puis 90. La première couche dépasse les
// 200 commandes que GCodeInfo lit au début du fichier
const std::string first_layer_moves = [] {
    std::string s;
    for (int i = 0; i < 200; ++i) {
        s += "G1 X60 Y50 E1\n";
    }
    return s;
}();
const std::string petg = R"(
M140 S85 ; set bed temp
M109 R170 ; wait for temp
M141 S35 ; set nominal chamber temp
M104 S170
M190 S85 ; wait for bed temp
M109 R170 ; wait for MBL temp
M104 S245
M109 S245
)" + first_layer_moves
    + R"(M104 S240 ; set temperature
M140 S90 ; set bed temperature
G1 X60 Y50 E1
M104 S0 ; turn off temperature
M140 S0 ; turn off heatbed
M141 S0 ; disable chamber control
)";
constexpr Preset petg_preset { .nozzle = 235, .bed = 80, .chamber = { .preset = 40, .max = 45 } };

TEST_CASE("priority: the first layer keeps its gap") {
    const std::vector<int> nozzle { 170, 240, 240, 235, 0 }, bed { 75, 75, 80, 0 };
    const Played gcode = play(petg + "; temperature = 240\n; first_layer_temperature = 245\n; bed_temperature = 90\n; first_layer_bed_temperature = 85\n", { petg_preset }, { 0 });
    CHECK(gcode.nozzle == nozzle);
    CHECK(gcode.bed == bed);
    CHECK(gcode.chamber == std::vector<int> { 40, 0 });
    // Un .bgcode ne donne pas la première couche : elle est lue dans le G-code de départ
    const Played bgcode = play(petg + "; temperature = 240\n; bed_temperature = 90\n", { petg_preset }, { 0 });
    CHECK(bgcode.nozzle == nozzle);
    CHECK(bgcode.bed == bed);
}

TEST_CASE("priority: inconsistent metadata, the file decides") {
    const Played p = play(petg + "; temperature = 200\n; first_layer_temperature = 245\n; bed_temperature = 40\n; first_layer_bed_temperature = 85\n", { petg_preset }, { 0 });
    CHECK(p.nozzle == std::vector<int> { 170, 245, 245, 240, 0 });
    CHECK(p.bed == std::vector<int> { 85, 85, 90, 0 });
}

// PLA (T0) et PETG (T1) sur le MMU3 : avant chaque T, la pointe (- 20 °C), puis la température de l'outil suivant
const std::string two_materials = R"(
M140 S60
M109 R170
M141 S20
M104 T0 S170
M190 S60
M104 S230
M109 S230
T0
G1 X50 Y50 E1
M104 S205
M104 S240
T1
G1 X50 Y50 E1
M104 S220
M104 S230
T0
G1 X50 Y50 E1
M140 S0
M141 S0
M104 S0
; temperature = 230,240,240,240,240
; first_layer_temperature = 230,240,240,240,240
; bed_temperature = 60,90,90,90,90
; first_layer_bed_temperature = 60,85,85,85,85
)";

TEST_CASE("priority: two materials, each its own nozzle, the coolest chamber") {
    const Played both = play(two_materials, { pla, petg_preset }, { 0, 1 });
    CHECK(both.nozzle == std::vector<int> { 170, 215, 215, 205, 235, 220, 215, 0 });
    CHECK(both.bed == std::vector<int> { 55, 55, 0 }); // le plateau du fichier est celui du PLA
    CHECK(both.chamber == std::vector<int> { 30, 0 });

    // PETG seul prioritaire : le PLA garde sa buse et son plateau, et plafonne la chambre à son maximum
    const Played one = play(two_materials, { pla_untouched, petg_preset }, { 0, 1 });
    CHECK(one.nozzle == std::vector<int> { 170, 230, 230, 205, 235, 220, 230, 0 });
    CHECK(one.bed == std::vector<int> { 60, 60, 0 });
    CHECK(one.chamber == std::vector<int> { 38, 0 });
}

TEST_CASE("priority: two materials at the same file temperature must agree") {
    constexpr Demand a { 230, 230, 215 }, b { 230, 230, 0 }, c { 230, 230, 225 };
    CHECK(target(230, std::array { a, a }) == 215);
    CHECK(target(230, std::array { a, b }) == std::nullopt);
    CHECK(target(230, std::array { b, a }) == std::nullopt);
    CHECK(target(230, std::array { a, c }) == std::nullopt);
}

TEST_CASE("priority: the preview only announces what is sure") {
    // Un .gcode donne tout : PLA à 215, PETG à 235
    constexpr Demand pla_known { 230, 230, 215 }, petg_known { 240, 245, 235 };
    CHECK(sure_target(230, std::array { pla_known, petg_known }) == 215);
    CHECK(sure_target(240, std::array { pla_known, petg_known }) == 235);
    // Première couche du PETG à la température du PLA : au départ le fichier décide, l'écran ne l'annonce pas
    constexpr Demand petg_low { 240, 230, 235 };
    CHECK(sure_target(230, std::array { pla_known, petg_low }) == std::nullopt);
    // Un .bgcode ne donne pas la première couche : sûr seulement si les outils demandent la même température
    constexpr Demand pla_bgcode { 230, 0, 215 }, petg_bgcode { 240, 0, 235 };
    CHECK(sure_target(230, std::array { pla_bgcode, pla_bgcode }) == 215);
    CHECK(sure_target(230, std::array { pla_bgcode, petg_bgcode }) == std::nullopt);
    // Métadonnées absentes
    CHECK(sure_target(0, std::array { Demand { 0, 0, 215 } }) == std::nullopt);
    CHECK(sure_target(60, std::array { Demand { 60, 60, 55 }, Demand { 0, 0, 55 } }) == std::nullopt);
}

TEST_CASE("priority: a temperature tower keeps the file's values") {
    // Calibration › Temperature Tower de PrusaSlicer 3 : un M104 par étage, de 230 à 190, sur un PLA à 230 partout
    const std::string tower = R"(
M109 R170
M104 S230
M109 S230
G1 X50 Y50 E1
M104 S230
G1 X50 Y50 E1
M104 S220
G1 X50 Y50 E1
M104 S230
M104 S0
)";
    const std::vector<int> steps { 215, 215, 230, 220, 230, 0 }; // la base seule est au préréglage, tous les étages au fichier
    CHECK(play(tower + pla_temps, { pla }, { 0 }).nozzle == steps);
    // Première couche à 235 : après le passage à 230, tout autre changement vient de la tour
    const std::string gap = "; temperature = 230\n; first_layer_temperature = 235\n";
    CHECK(play("M104 S235\nM109 S235\nG1 X5 Y5 E1\nM104 S230\nM104 S220\nM104 S230\n" + gap, { pla }, { 0 }).nozzle == std::vector<int> { 220, 220, 215, 220, 230 });
}

TEST_CASE("priority: objects printed one after the other keep the preset") {
    // Chaque objet refait sa première couche ; une température inconnue du fichier (une tour parmi eux) rend la main au fichier
    const std::string objects = "M104 S235\nM109 S235\nG1 X5 Y5 E1\nM104 S230\nG1 X5 Y5 E1\nM104 S235\nG1 X90 Y5 E1\nM104 S230\n";
    const std::string gap = "; temperature = 230\n; first_layer_temperature = 235\n";
    CHECK(play(objects + gap, { pla }, { 0 }, false).nozzle == std::vector<int> { 220, 220, 215, 220, 215 });
    CHECK(play(objects + "M104 S200\nM104 S230\n" + gap, { pla }, { 0 }, false).nozzle == std::vector<int> { 220, 220, 215, 220, 215, 200, 230 });
}

TEST_CASE("priority: chamber, never above any material's maximum") {
    CHECK(chamber_target(std::array { ChamberDemand { 50, 38 } }) == 38); // PLA réglé trop chaud
    CHECK(chamber_target(std::array { ChamberDemand { 60, 75 }, ChamberDemand { 0, 38 } }) == 38); // ABS prioritaire, support en PLA
    CHECK(chamber_target(std::array { ChamberDemand { 30, 38 }, ChamberDemand { 40, 45 } }) == 30);
    CHECK(chamber_target(std::array { ChamberDemand { 30, 0 } }) == 30); // matière sans maximum
    CHECK(chamber_target(std::array { ChamberDemand { 0, 38 } }) == 0);
    CHECK(chamber_target(std::span<const ChamberDemand> {}) == 0);
}

TEST_CASE("priority: the vents follow the preset only if every material has one") {
    CHECK(all_have_target(std::array { ChamberDemand { 30, 38 }, ChamberDemand { 40, 45 } }));
    CHECK_FALSE(all_have_target(std::array { ChamberDemand { 30, 38 }, ChamberDemand { 0, 75 } })); // ABS sans case : la règle de Prusa
    CHECK_FALSE(all_have_target(std::span<const ChamberDemand> {}));
}

TEST_CASE("priority: M191 never waits longer than the file") {
    const auto wait = [](int16_t file, int16_t preset, bool heat, bool cool, float current) { return chamber_order(file, preset, heat, cool, current, true)->wait; };
    CHECK(chamber_order(40, 60, true, false, 25, true)->target == 60);
    CHECK(wait(40, 60, true, false, 25) == 40); // S : le minimum du fichier, pas la cible du préréglage
    CHECK(wait(40, 30, true, false, 25) == 30); // préréglage plus froid : 40 ne viendrait jamais
    CHECK(wait(30, 40, false, true, 50) == 40); // C : la chambre ne descendra pas sous 40
    CHECK(wait(40, 60, true, true, 25) == 40); // R : en chauffant
    CHECK(wait(40, 60, true, true, 70) == 60); // R : en refroidissant
    // S0 : au départ (plateau chaud), pas de cible dans le fichier ; à la fin, la chambre est coupée
    CHECK(chamber_order(0, 30, false, false, 25, true)->target == 30);
    CHECK_FALSE(chamber_order(0, 30, false, false, 25, false).has_value());
}

TEST_CASE("priority: one bit per preset and parameter") {
    Masks m {};
    m = with(m, chamber, 0, true);
    m = with(m, nozzle, 31, true);
    CHECK(wins(m, chamber, 0));
    CHECK(wins(m, nozzle, 31));
    CHECK_FALSE(wins(m, bed, 0));
    CHECK_FALSE(wins(m, nozzle, 32));
    CHECK(with(with(m, chamber, 0, false), nozzle, 31, false) == Masks {});
}
