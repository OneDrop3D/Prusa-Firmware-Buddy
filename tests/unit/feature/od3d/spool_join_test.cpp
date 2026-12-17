// OneDrop3D (F3) : choix des relais de bobine.
#include <feature/od3d/spool_join_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::spool_join_math;

namespace {

constexpr Links in_order { 0, 1, 2, 3, 4 }; ///< sans association : T1 sur l'emplacement 1 … T5 sur le 5
constexpr Links no_join { none, none, none, none, none };

/// Bobines par une lettre : la même lettre, la même bobine ; « . » : emplacement sans matière ou sans couleur
auto same(const char *spools) {
    return [spools](uint8_t a, uint8_t b) { return spools[a] != '.' && spools[a] == spools[b]; };
}

} // namespace

TEST_CASE("relais : un outil que le fichier n'emploie pas n'occupe pas son emplacement") {
    // Le bug : « Imprimer » part sans association, l'ordre 1→1 … 5→5 faisait croire les 5 emplacements pris
    CHECK(used_slots(in_order, 0b00001) == 0b00001);
    CHECK(used_slots(in_order, 0b10100) == 0b10100);
    CHECK(used_slots(in_order, 0) == 0);
    CHECK(used_slots({ 4, 1, 2, 3, 0 }, 0b00001) == 0b10000); // T1 associé à l'emplacement 5
    CHECK(used_slots({ none, 1, none, none, none }, 0b00011) == 0b00010); // association de Connect, incomplète
}

TEST_CASE("relais : deux bobines pareilles en 1 et 4, un fichier sur la 1") {
    const uint8_t used = used_slots(in_order, 0b00001);
    CHECK(automatic(no_join, used, 0, same("nrbnv")) == Links { 3, none, none, none, none });
    // Même chose avec l'emplacement 4 employé par un autre outil du fichier : personne de libre
    CHECK(automatic(no_join, 0b01001, 0, same("nrbnv")) == no_join);
    // Ni une autre bobine, ni une bobine sans couleur
    CHECK(automatic(no_join, used, 0, same("nrbgv")) == no_join);
    CHECK(automatic(no_join, used, 0, same(".....")) == no_join);
}

TEST_CASE("relais : en chaîne, une bobine libre ne sert qu'une fois") {
    CHECK(automatic(no_join, 0b00001, 0, same("nrnnv")) == Links { 2, none, 3, none, none });
    // Deux outils noirs, une seule noire libre : au premier des deux
    CHECK(automatic(no_join, 0b00011, 0, same("nnnrv")) == Links { 2, none, none, none, none });
    // Le départ peut être après ses relais
    CHECK(automatic(no_join, 0b10000, 0, same("nrnbn")) == Links { 2, none, none, none, 0 });
}

TEST_CASE("relais : ceux déjà choisis restent, une bobine finie ou coupée ne relaie personne") {
    // 1 → 2 choisi à la main (autre couleur) : la 4e bobine vient derrière
    CHECK(automatic({ 1, none, none, none, none }, 0b00001, 0, same("nrbnv")) == Links { 1, 3, none, none, none });
    // La 4 déjà relais de la 5 : pas prise une 2e fois
    CHECK(automatic({ none, none, none, none, 3 }, 0b10001, 0, same("nrbnv")) == Links { none, none, none, none, 3 });
    CHECK(automatic(no_join, 0b00001, 0b01000, same("nrbnn")) == Links { 4, none, none, none, none });
}
