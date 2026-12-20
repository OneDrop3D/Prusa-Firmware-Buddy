// OneDrop3D (17/12) : quelle bobine pour chaque outil du fichier — tout le tableau du § 7 de l'étude, et les couleurs du § 4.
#include <feature/od3d/spool_assign_math_od3d.hpp>
#include <feature/od3d/spool_join_math_od3d.hpp>
#include <gui/od3d/spool_draw.hpp>

#include <catch2/catch_test_macros.hpp>
#include <cstring>

using namespace od3d::spool_assign;
namespace tint = od3d::spool::tint;

namespace {

constexpr auto no_colour = std::nullopt;
constexpr int unknown = -1;
constexpr uint8_t nozzle_empty = 0xff;

Spool spool(const char *material, std::optional<Color> color, int left_g) {
    Spool s;
    strncpy(s.material.data(), material, s.material.size() - 1);
    s.family = color ? family_of(*color) : Family::unknown;
    s.left_g = int16_t(left_g);
    return s;
}

/// L'outil numéro tool (0 à 4) du fichier
Tool tool(uint8_t number, const char *material, std::optional<Color> color, float grams) {
    return { .material = material, .need_g = need(grams), .family = file_family(number, color) };
}

const Color file_red = Color::from_raw(0xFF0000), file_black = Color::from_raw(0x000000), file_blue = Color::from_raw(0x0000FF);

const Spool no_spool = spool("", no_colour, unknown);
const Spool white = spool("PLA", tint::white, 800);

} // namespace

TEST_CASE("bobines : rouge demandé en 1, rouge en 5") {
    const Spools spools { spool("PLA", tint::blue, 800), white, white, white, spool("PLA", tint::red, 800) };
    // Échange complet : l'outil 5 prend la place laissée, aucun outil sans emplacement
    CHECK(assign({ tool(0, "PLA", file_red, 50) }, spools, slicer_order, nozzle_empty) == Order { 4, 1, 2, 3, 0 });
}

TEST_CASE("bobines : deux noirs, 900 g et 200 g") {
    const Spools spools { spool("PLA", tint::black, 900), white, white, spool("PLA", tint::black, 200), white };
    CHECK(assign({ tool(0, "PLA", file_black, 50) }, spools, slicer_order, nozzle_empty)[0] == 3); // la plus entamée
    CHECK(assign({ tool(0, "PLA", file_black, 300) }, spools, slicer_order, nozzle_empty)[0] == 0); // celle qui suffit
    CHECK(assign({ tool(0, "PLA", file_black, 190) }, spools, slicer_order, nozzle_empty)[0] == 0); // 190 g et 10 % : 209 g
}

TEST_CASE("bobines : aucune ne suffit, la plus grosse d'abord, l'autre la relaie") {
    const Spools spools { spool("PLA", tint::black, 100), white, white, spool("PLA", tint::black, 400), white };
    const Order order = assign({ tool(0, "PLA", file_black, 450) }, spools, slicer_order, nozzle_empty);
    CHECK(order[0] == 3);
    using namespace od3d::spool_join_math;
    const auto same = [&](uint8_t a, uint8_t b) { return same_spool(spools[a], spools[b]); };
    CHECK(planned(no_links, used_slots(order, 0b00001), 0, no_links, 0, same, same)[3] == 0);
}

TEST_CASE("bobines : fichier sans couleur") {
    const Spools spools { spool("PLA", tint::black, 900), spool("PLA", tint::red, 50), white, spool("PLA", tint::black, 200), white };
    // Celle du trancheur, ou sa jumelle plus entamée ; jamais la rouge, plus entamée encore
    CHECK(assign({ tool(0, "PLA", no_colour, 20) }, spools, slicer_order, nozzle_empty)[0] == 3);
    Spools alone = spools;
    alone[3] = white;
    CHECK(assign({ tool(0, "PLA", no_colour, 20) }, alone, slicer_order, nozzle_empty) == slicer_order);
    // Bobine du trancheur sans couleur : rien à comparer
    Spools no_colours = spools;
    no_colours[0].family = Family::unknown;
    CHECK(assign({ tool(0, "PLA", no_colour, 20) }, no_colours, slicer_order, nozzle_empty) == slicer_order);
    // Ni couleur ni matière dans le fichier : pareil
    CHECK(assign({ tool(0, "", no_colour, 20) }, spools, slicer_order, nozzle_empty)[0] == 3);
    CHECK(assign({ tool(0, "---", no_colour, 20) }, spools, slicer_order, nozzle_empty)[0] == 3);
}

TEST_CASE("bobines : couleur absente, l'ordre du trancheur, signalé") {
    const Spools spools { spool("PLA", tint::blue, 800), white, white, white, white };
    const Tool red = tool(0, "PLA", file_red, 50);
    CHECK(assign({ red }, spools, slicer_order, nozzle_empty) == slicer_order);
    CHECK(wrong_colour(red, spools[0]));
    CHECK_FALSE(wrong_colour(tool(0, "PLA", file_blue, 50), spools[0]));
    CHECK_FALSE(wrong_colour(tool(0, "PLA", no_colour, 50), spools[0])); // rien de demandé
    CHECK_FALSE(wrong_colour(red, spool("PLA", no_colour, 800))); // couleur de la bobine pas connue
    CHECK_FALSE(wrong_colour(tool(0, "PETG", file_red, 50), spools[0])); // une autre matière : son alerte à elle
    CHECK_FALSE(wrong_colour({}, spools[0])); // outil pas employé
}

TEST_CASE("bobines : matière absente, l'ordre du trancheur") {
    const Spools spools { spool("PLA", tint::red, 800), white, white, white, spool("PLA", tint::red, 100) };
    CHECK(assign({ tool(0, "PETG", file_red, 50) }, spools, slicer_order, nozzle_empty) == slicer_order);
    // Sans couleur dans le fichier non plus : jamais la famille d'une bobine d'une autre matière
    CHECK(assign({ tool(0, "PETG", no_colour, 50) }, spools, slicer_order, nozzle_empty) == slicer_order);
    CHECK(assign({ tool(0, "PETG", file_red, 50) }, { no_spool, no_spool, no_spool, no_spool, no_spool }, slicer_order, nozzle_empty) == slicer_order);
}

TEST_CASE("bobines : jamais une autre matière, même de la bonne couleur") {
    // Le PETG rouge, presque plein ou presque vide, ne remplace pas le PLA : pas même pour une bobine finie
    for (const int left : { 900, 60, unknown }) {
        const Spools spools { spool("PLA", tint::red, 0), spool("PETG", tint::red, left), no_spool, no_spool, no_spool };
        CHECK(assign({ tool(0, "PLA", file_red, 50) }, spools, slicer_order, 1) == slicer_order);
    }
}

TEST_CASE("bobines : reste inconnu") {
    const auto choice = [](int first, int second) {
        const Spools spools { spool("PLA", tint::black, first), white, white, spool("PLA", tint::black, second), white };
        return assign({ tool(0, "PLA", file_black, 100) }, spools, slicer_order, nozzle_empty)[0];
    };
    CHECK(choice(unknown, 800) == 3); // après une bobine connue qui suffit
    CHECK(choice(50, unknown) == 3); // avant une connue qui ne suffit pas
    CHECK(choice(unknown, unknown) == 0); // deux inconnues : l'ordre du trancheur
    CHECK(choice(0, 50) == 3); // 0 g : en dernier
    CHECK(choice(0, unknown) == 3);
    CHECK(choice(50, 0) == 0);
}

TEST_CASE("bobines : deux outils noirs") {
    const Tool small = tool(0, "PLA", file_black, 50), big = tool(1, "PLA", file_black, 300);
    // Deux bobines noires : une chacun, la petite au petit besoin
    Spools spools { spool("PLA", tint::black, 900), spool("PLA", tint::black, 200), white, white, white };
    CHECK(assign({ small, big }, spools, slicer_order, nozzle_empty) == Order { 1, 0, 2, 3, 4 });
    CHECK(assign({ big, small }, spools, slicer_order, nozzle_empty) == slicer_order);
    // Les deux suffisent aux deux : rien ne bouge
    spools[1].left_g = 700;
    CHECK(assign({ small, big }, spools, slicer_order, nozzle_empty) == slicer_order);

    // Une seule noire, en 5 : l'un la prend, l'autre garde l'ordre du trancheur, signalé
    const Spools one { spool("PLA", tint::red, 800), spool("PLA", tint::blue, 800), white, white, spool("PLA", tint::black, 800) };
    const Order order = assign({ small, big }, one, slicer_order, nozzle_empty);
    CHECK(order == Order { 0, 4, 2, 3, 1 });
    CHECK(wrong_colour(small, one[order[0]]));
    CHECK_FALSE(wrong_colour(big, one[order[1]]));
}

TEST_CASE("bobines : couleurs inversées entre 1 et 2") {
    const Spools spools { spool("PLA", tint::blue, 800), spool("PLA", tint::red, 800), white, white, white };
    CHECK(assign({ tool(0, "PLA", file_red, 50), tool(1, "PLA", file_blue, 50) }, spools, slicer_order, nozzle_empty) == Order { 1, 0, 2, 3, 4 });
}

TEST_CASE("bobines : à égalité, celle qui est déjà dans la buse") {
    const Spools spools { spool("PLA", tint::blue, 800), white, spool("PLA", tint::red, 500), spool("PLA", tint::red, 500), white };
    CHECK(assign({ tool(0, "PLA", file_red, 50) }, spools, slicer_order, nozzle_empty)[0] == 2);
    CHECK(assign({ tool(0, "PLA", file_red, 50) }, spools, slicer_order, 3)[0] == 3);
}

TEST_CASE("bobines : fichier mono-outil, à partir de l'emplacement choisi comme avant") {
    // single_tool_slot() a pris le PETG de l'emplacement 3 : la règle part de là
    const Order direct { 2, 1, 0, 3, 4 };
    Spools spools { spool("PLA", tint::red, 800), white, spool("PETG", tint::black, 800), spool("PETG", tint::red, 800), white };
    CHECK(assign({ tool(0, "PETG", Color::from_raw(0xFF8000), 50) }, spools, direct, nozzle_empty) == direct); // couleur du profil
    CHECK(assign({ tool(0, "PETG", file_red, 50) }, spools, direct, nozzle_empty)[0] == 3);
    CHECK(assign({ tool(0, "PETG", file_blue, 50) }, spools, direct, nozzle_empty) == direct);
}

TEST_CASE("bobines : aucun outil sans emplacement, quels que soient les outils employés") {
    const Spools spools { spool("PLA", tint::red, 40), spool("PLA", tint::black, 300), spool("PETG", tint::red, 300), spool("PLA", tint::red, 900), spool("PLA", tint::black, unknown) };
    const Color colours[] = { file_red, file_black };
    for (unsigned used = 0; used < 32; ++used) {
        for (unsigned c = 0; c < 32; ++c) {
            Tools tools;
            for (uint8_t g = 0; g < slots; ++g) {
                if (used & (1 << g)) {
                    tools[g] = tool(g, g == 2 ? "PETG" : "PLA", colours[(c >> g) & 1], 30.f * float(g + 1));
                }
            }
            const Order order = assign(tools, spools, slicer_order, 3);
            unsigned seen = 0;
            for (uint8_t g = 0; g < slots; ++g) {
                seen |= 1u << order[g];
                // La matière de l'emplacement du trancheur : jamais une autre à sa place pour un outil employé
                if (tools[g].need_g) {
                    REQUIRE(strcmp(spools[order[g]].material.data(), spools[g].material.data()) == 0);
                }
            }
            REQUIRE(seen == 0b11111);
        }
    }
}

TEST_CASE("couleurs : les 9 teintes des bobines, chacune sa famille") {
    CHECK(family_of(tint::black) == Family::black);
    CHECK(family_of(tint::white) == Family::white);
    CHECK(family_of(tint::grey) == Family::grey);
    CHECK(family_of(tint::red) == Family::red);
    CHECK(family_of(tint::orange) == Family::orange);
    CHECK(family_of(tint::yellow) == Family::yellow);
    CHECK(family_of(tint::green) == Family::green);
    CHECK(family_of(tint::blue) == Family::blue);
    CHECK(family_of(tint::violet) == Family::violet);
}

TEST_CASE("couleurs : celles des fichiers") {
    const auto family = [](uint32_t rgb) { return family_of(Color::from_raw(rgb)); };
    // Pures, là où un seuil de distance échoue (rouge pur à 0,18 du nôtre, vert pur à 0,34)
    CHECK(family(0xFF0000) == Family::red);
    CHECK(family(0x00FC00) == Family::green);
    CHECK(family(0x0000FF) == Family::blue);
    CHECK(family(0x000000) == Family::black);
    CHECK(family(0xFFFFFF) == Family::white);
    CHECK(family(0x808080) == Family::grey);
    // Lues dans de vrais fichiers
    CHECK(family(0xFF9400) == Family::orange);
    CHECK(family(0xE9FFE8) == Family::white);
    CHECK(family(0xFF00FF) == Family::violet);
    CHECK(family(0x3D3E3D) == Family::black);
    // Courantes
    CHECK(family(0x191970) == Family::blue); // bleu nuit
    CHECK(family(0xFFD700) == Family::yellow); // or
    CHECK(family(0xD4AF37) == Family::yellow);
    CHECK(family(0x87CEEB) == Family::blue); // ciel
    CHECK(family(0x26A69A) == Family::green); // turquoise
    CHECK(family(0xF5F5DC) == Family::white); // beige
    CHECK(family(0xFFC0CB) == Family::pink);
    CHECK(family(0x8B4513) == Family::brown);
    CHECK(family(0xED6B21) == Family::orange); // orange de Prusa
}

TEST_CASE("couleurs : celle du profil de PrusaSlicer n'est pas un choix") {
    const uint32_t profile[] = { 0xFF8000, 0xDB5182, 0x3EC0FF, 0xFF4F4F, 0xFBEB7D };
    for (uint8_t g = 0; g < slots; ++g) {
        CHECK(file_family(g, Color::from_raw(profile[g])) == Family::unknown);
        CHECK(file_family((g + 1) % slots, Color::from_raw(profile[g])) != Family::unknown); // la même, sur un autre outil : choisie
    }
    CHECK(file_family(0, std::nullopt) == Family::unknown);
    CHECK_FALSE(file_colour(1, Color::from_raw(profile[1]))); // l'écran dit « pas de couleur », il ne montre pas le rose du profil
    CHECK(file_colour(0, Color::from_raw(profile[1])) == Color::from_raw(profile[1]));
    CHECK_FALSE(file_colour(0, std::nullopt));
    CHECK(file_family(7, Color::from_raw(0xFF0000)) == Family::red);

    // Le piège : l'outil 3 laissé sur le bleu clair du profil, un noir en 3 et un bleu en 5 : on reste sur le noir
    const Spools spools { white, white, spool("PLA", tint::black, 800), white, spool("PLA", tint::blue, 800) };
    Tools tools;
    tools[2] = tool(2, "PLA", Color::from_raw(0x3EC0FF), 50);
    CHECK(assign(tools, spools, slicer_order, nozzle_empty) == slicer_order);
}

TEST_CASE("bobines : laquelle peut en relayer une autre") {
    const Spool red = spool("PLA", tint::red, 100);
    CHECK(same_spool(red, spool("PLA", file_red, 900))); // deux rouges différents : la même famille
    CHECK_FALSE(same_spool(red, spool("PLA", tint::blue, 900)));
    CHECK_FALSE(same_spool(red, spool("PLA+", tint::red, 900)));
    CHECK_FALSE(same_spool(red, spool("PLA", no_colour, 900)));
    CHECK_FALSE(same_spool(spool("PLA", no_colour, 900), spool("PLA", no_colour, 900))); // couleurs inconnues : peut-être pas les mêmes
    CHECK(same_material(red, spool("PLA", no_colour, 900)));
    CHECK_FALSE(same_material(no_spool, no_spool));
}

TEST_CASE("bobines : grammes à prévoir") {
    CHECK(need(101) == 112); // 111,1 : arrondi au-dessus
    CHECK(need(0.0004f) == 1); // employé, si peu que ce soit
    CHECK(need(1e6f) == 30'000);
}
