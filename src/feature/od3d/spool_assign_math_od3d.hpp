/// @file
/// OneDrop3D (17/12) : quelle bobine pour chaque outil du fichier, partie pure, testée dans tests/unit/feature/od3d
/// (spool_assign_test.cpp). La même règle sert à « Avant l'impression » et au départ (spool_assign_od3d.hpp) : l'écran
/// montre ce qui sera fait. « Outil » : un T du fichier ; « emplacement » : une bobine du MMU.
///
/// Un outil ne quitte l'emplacement du trancheur que pour une bobine de la même matière et de la même famille de couleur
/// (celle du fichier ; sinon celle de la bobine du trancheur). Parmi les 120 ordres des 5 emplacements où c'est respecté,
/// on prend, dans cet ordre : le moins de bobines fausses (matière ou couleur), le moins de bobines trop courtes, le
/// moins de restes inconnus, la plus grosse des trop courtes, la plus entamée de celles qui suffisent, le moins de
/// changements, la bobine déjà dans la buse. L'ordre du trancheur est toujours permis : il y a toujours une réponse, et
/// chaque outil garde un emplacement.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utils/color.hpp>

namespace od3d::spool_assign {

inline constexpr uint8_t slots = 5; ///< MMU3

/// Familles de couleur : un fichier et une bobine n'ont jamais la même teinte exacte (notre noir est #2A2A33). Les 9
/// premières dans l'ordre d'atelier::paints, les couleurs de l'assistant de bobine
enum class Family : uint8_t {
    unknown,
    black,
    white,
    grey,
    red,
    orange,
    yellow,
    green,
    blue,
    violet,
    pink,
    brown,
};

Family family_of(Color color);

/// Couleur demandée par le fichier pour l'outil tool (« extruder_colour ») ; nullopt si elle manque, ou si c'est celle que
/// le profil de PrusaSlicer donne d'office à cet outil : personne ne l'a choisie, un écran dit « pas de couleur »
std::optional<Color> file_colour(uint8_t tool, std::optional<Color> color);
/// Celle avec laquelle PrusaSlicer a dessiné l'outil : asked (file_colour), sinon celle du profil
Color drawn_colour(uint8_t tool, std::optional<Color> asked);
Family file_family(uint8_t tool, std::optional<Color> color);

/// Ce que le fichier demande à un outil
struct Tool {
    const char *material = ""; ///< « PLA » ; vide ou « --- » : pas dit
    uint16_t need_g = 0; ///< need() ; 0 : outil pas employé
    Family family = Family::unknown;
};

/// Une bobine
struct Spool {
    std::array<char, 8> material {}; ///< vide : emplacement sans matière
    int16_t left_g = -1; ///< reste ; -1 : inconnu
    Family family = Family::unknown;
};

using Tools = std::array<Tool, slots>;
using Spools = std::array<Spool, slots>;
using Order = std::array<uint8_t, slots>; ///< emplacement de chaque outil : toujours les 5, une fois chacun

inline constexpr Order slicer_order { 0, 1, 2, 3, 4 };

/// Même matière, connue
constexpr bool same_material(const Spool &a, const Spool &b) {
    return a.material[0] && std::string_view(a.material.data()) == std::string_view(b.material.data());
}

/// Même matière et même famille de couleur, connues : l'une peut remplacer ou relayer l'autre sans que ça se voie
constexpr bool same_spool(const Spool &a, const Spool &b) {
    return same_material(a, b) && a.family != Family::unknown && a.family == b.family;
}

/// Grammes à prévoir pour un outil employé : ceux du fichier et 10 % (suivi du poids à ±5 %, purges)
uint16_t need(float grams);

/// direct : l'emplacement de chaque outil sans la règle (slicer_order ; fichier mono-outil : single_tool_slot) ;
/// in_nozzle : l'emplacement dans la buse (slots ou plus : aucun)
Order assign(const Tools &tools, const Spools &spools, const Order &direct, uint8_t in_nozzle);

/// La bonne matière, mais pas la couleur que le fichier demande (les deux couleurs connues)
bool wrong_colour(const Tool &tool, const Spool &spool);

} // namespace od3d::spool_assign
