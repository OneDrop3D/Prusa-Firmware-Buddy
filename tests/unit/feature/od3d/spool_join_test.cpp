// OneDrop3D (F3) : choix des relais de bobine.
#include <feature/od3d/spool_join_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::spool_join_math;

namespace {

constexpr Links in_order { 0, 1, 2, 3, 4 }; ///< sans association : T1 sur l'emplacement 1 … T5 sur le 5

/// Bobines par une lettre : la même lettre, la même bobine ; « . » : emplacement sans matière ou sans couleur
auto same(const char *spools) {
    return [spools](uint8_t a, uint8_t b) { return spools[a] != '.' && spools[a] == spools[b]; };
}

constexpr auto any_material = [](uint8_t, uint8_t) { return true; };

/// Relais automatiques seuls
Links automatic(const Links &next, uint8_t used, uint8_t unusable, const char *spools) {
    return planned(next, used, 0, no_links, unusable, any_material, same(spools));
}

/// Garder un relais entre deux bobines différentes (choisi), ou encore pareilles : la règle de move_spool_joins
auto keep(const char *spools) {
    return [spools](uint8_t s, uint8_t to, uint8_t new_s, uint8_t new_to) { return spools[s] != spools[to] || spools[new_s] == spools[new_to]; };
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
    CHECK(automatic(no_links, used, 0, "nrbnv") == Links { 3, none, none, none, none });
    // Même chose avec l'emplacement 4 employé par un autre outil du fichier : personne de libre
    CHECK(automatic(no_links, 0b01001, 0, "nrbnv") == no_links);
    // Ni une autre bobine, ni une bobine sans couleur
    CHECK(automatic(no_links, used, 0, "nrbgv") == no_links);
    CHECK(automatic(no_links, used, 0, ".....") == no_links);
}

TEST_CASE("relais : en chaîne, une bobine libre ne sert qu'une fois") {
    CHECK(automatic(no_links, 0b00001, 0, "nrnnv") == Links { 2, none, 3, none, none });
    // Deux outils noirs, une seule noire libre : au premier des deux
    CHECK(automatic(no_links, 0b00011, 0, "nnnrv") == Links { 2, none, none, none, none });
    // Le départ peut être après ses relais
    CHECK(automatic(no_links, 0b10000, 0, "nrnbn") == Links { 2, none, none, none, 0 });
}

TEST_CASE("relais : ceux déjà choisis restent, une bobine finie ou coupée ne relaie personne") {
    // 1 → 2 choisi à la main (autre couleur) : la 4e bobine vient derrière
    CHECK(automatic({ 1, none, none, none, none }, 0b00001, 0, "nrbnv") == Links { 1, 3, none, none, none });
    // La 4 déjà relais de la 5 : pas prise une 2e fois
    CHECK(automatic({ none, none, none, none, 3 }, 0b10001, 0, "nrbnv") == Links { none, none, none, none, 3 });
    CHECK(automatic(no_links, 0b00001, 0b01000, "nrbnn") == Links { 4, none, none, none, none });
}

TEST_CASE("relais : les règles « Quand n est vide », avant les automatiques") {
    const Links rules { 1, none, none, none, 2 }; // 1 → 2, 5 → 3
    CHECK(planned(no_links, 0b00001, 0, rules, 0, any_material, same("nrbnv")) == Links { 1, 3, none, none, none }); // la 5 ne sert pas
    // Vers un emplacement employé : non ; vers une autre matière : jamais
    CHECK(planned(no_links, 0b00011, 0, rules, 0, any_material, same("nrbgv")) == no_links);
    CHECK(planned(no_links, 0b00001, 0, rules, 0, same("nrbgv"), same("nrbgv")) == no_links);
    // Derrière un relais déjà là, à la suite
    CHECK(planned({ none, none, none, 0, none }, 0b01000, 0, rules, 0, any_material, same("nrbgv")) == Links { 1, none, none, 0, none });
}

TEST_CASE("relais : des règles en chaîne à rebours gardent tous leurs maillons") {
    // 5 → 1, 1 → 2 : la règle de 1 ne compte qu'une fois 1 devenu le relais de 5
    CHECK(planned(no_links, 0b10000, 0, { 1, none, none, none, 0 }, 0, any_material, same(".....")) == Links { 1, none, none, none, 0 });
    // Le pire ordre, 5 → 4 → 3 → 2 → 1 ; puis une boucle 5 → 1 → 5 : le départ ne se relaie pas lui-même
    CHECK(planned(no_links, 0b10000, 0, { none, 0, 1, 2, 3 }, 0, any_material, same(".....")) == Links { none, 0, 1, 2, 3 });
    CHECK(planned(no_links, 0b10000, 0, { 4, none, none, none, 0 }, 0, any_material, same(".....")) == Links { none, none, none, none, 0 });
    // Un maillon au bout passe toujours avant les relais automatiques
    CHECK(planned(no_links, 0b10000, 0, { 1, none, none, none, 0 }, 0, any_material, same("nrnbn")) == Links { 1, 2, none, none, 0 });
}

TEST_CASE("relais : retiré à l'écran d'association, il n'est pas remis au départ (MMU-6)") {
    // Bobines pareilles en 1 et 4 : la 4 retirée ne relaie plus la 1 ; une autre pareille le peut encore
    CHECK(planned(no_links, 0b00001, 0b01000, no_links, 0, any_material, same("nrbnv")) == no_links);
    CHECK(planned(no_links, 0b00001, 0b01000, no_links, 0, any_material, same("nrbnn")) == Links { 4, none, none, none, none });
    // Ni par une règle des réglages ; choisie de nouveau à la main, elle reste
    CHECK(planned(no_links, 0b00001, 0b01000, { 3, none, none, none, none }, 0, any_material, same("nrbnv")) == no_links);
    CHECK(planned({ 3, none, none, none, none }, 0b00001, 0b01000, no_links, 0, any_material, same("nrbnv")) == Links { 3, none, none, none, none });
}

TEST_CASE("relais : une boucle ne bloque pas") {
    const Links loop { 1, 2, 0, none, none };
    CHECK(in_chains(loop, 0b00001) == 0b00111);
    int seen = 0;
    for_chain(loop, 0, [&](uint8_t) { ++seen; });
    CHECK(seen == slots);
    (void)planned(loop, 0b00001, 0, in_order, 0, any_material, same("nnnnn")); // finit
    CHECK(chain_left(loop, 0, [](uint8_t) { return 1; }) == slots);
}

TEST_CASE("relais : changer de bobine pendant la chauffe garde ceux qui ont été choisis") {
    // T1 sur la 1 (noire), relayée par la 2 (rouge), choisi à la main ; T1 passe sur la 5 (verte)
    CHECK(exchanged({ 1, none, none, none, none }, 0, 4, 0b10000, keep("nrbgv")) == Links { none, none, none, none, 1 });
    // La bobine choisie est son propre relais : il se retourne
    CHECK(exchanged({ 1, none, none, none, none }, 0, 1, 0b00010, keep("nrbgv")) == Links { none, 0, none, none, none });
    // Deux outils échangés : chacun garde son relais
    CHECK(exchanged({ 2, 3, none, none, none }, 0, 1, 0b00011, keep("nrbgv")) == Links { 3, 2, none, none, none });
    // Relais d'un outil que l'échange ne touche pas
    CHECK(exchanged({ none, none, 3, none, none }, 0, 1, 0b00110, keep("nrbgv")) == Links { none, none, 3, none, none });
}

TEST_CASE("relais : changer de bobine retire ceux qui n'ont plus de sens, et leur suite") {
    // Noire relayée par la noire 4 (automatique), puis la 3 ; T1 passe sur la rouge : la noire ne la relaie pas
    CHECK(exchanged({ 3, none, none, 2, none }, 0, 1, 0b00010, keep("nrbnv")) == no_links);
    // Vers l'autre noire : elle est relayée par la première
    CHECK(exchanged({ 3, none, none, none, none }, 0, 3, 0b01000, keep("nrbnv")) == Links { none, none, none, 0, none });
}

TEST_CASE("relais : reste d'une bobine et de ses relais") {
    const int left[] = { 100, 50, 900, -1, 0 };
    const auto of = [&](uint8_t s) { return left[s]; };
    CHECK(chain_left(no_links, 0, of) == 100);
    CHECK(chain_left({ 2, none, 1, none, none }, 0, of) == 1050); // 1 → 3 → 2
    CHECK(chain_left({ 3, none, none, 2, none }, 0, of) == -1); // un reste inconnu : pas d'alerte
    CHECK(chain_left(no_links, 4, of) == 0);
}
