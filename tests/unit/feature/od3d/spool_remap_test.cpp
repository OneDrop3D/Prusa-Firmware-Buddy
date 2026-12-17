// OneDrop3D (17/12) : la bobine d'un outil changée après le départ, avant le premier T.
#include <feature/od3d/spool_remap_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::spool_remap;
using od3d::spool_assign::Order;
using od3d::spool_assign::slicer_order;

TEST_CASE("changer de bobine : un échange complet") {
    CHECK(exchanged(slicer_order, 2, 4) == Order { 0, 1, 4, 3, 2 }); // l'outil 5 prend l'emplacement laissé
    CHECK(exchanged({ 4, 1, 2, 3, 0 }, 0, 0) == slicer_order); // et retour
    CHECK(exchanged(slicer_order, 1, 1) == slicer_order);

    // Association incomplète (écran de Prusa, Connect) : un emplacement libre, personne à déplacer
    constexpr uint8_t none = 0xff;
    CHECK(exchanged({ 3, none, none, none, none }, 0, 1) == Order { 1, none, none, none, none });
    CHECK(exchanged({ 3, 1, none, none, none }, 0, 1) == Order { 1, 3, none, none, none });
}

TEST_CASE("changer de bobine : jamais un outil sans emplacement, ni deux sur le même") {
    Order order = slicer_order;
    for (uint8_t i = 0; i < 100; ++i) {
        order = exchanged(order, i % 5, (i * 3 + i / 7) % 5);
        REQUIRE(order[i % 5] == (i * 3 + i / 7) % 5);
        unsigned seen = 0;
        for (const uint8_t s : order) {
            seen |= 1u << s;
        }
        REQUIRE(seen == 0b11111);
    }
}

namespace {

constexpr View heating { .printing = true, .first_tool_pending = true, .mmu_active = true, .pa_measuring = false };

/// Fenêtre ouverte, puis fermée par v ; rend la raison après un retour à la chauffe
Refusal closed_by(const View &v) {
    Window w;
    w.open(true);
    w.step(heating);
    REQUIRE(w.state() == Refusal::none);
    w.step(v);
    const Refusal why = w.state();
    // Tout redevient comme au départ (mesure finie, MMU revenu, T suivant attendu) : elle reste fermée, pour la même raison
    for (int i = 0; i < 3; ++i) {
        w.step(heating);
        REQUIRE(w.state() == why);
    }
    return why;
}

} // namespace

TEST_CASE("changer de bobine : la fenêtre se ferme une fois, et dit pourquoi") {
    View v = heating;
    v.first_tool_pending = false; // le T a pris l'association : il charge, ou a chargé
    CHECK(closed_by(v) == Refusal::too_late);
    v = heating;
    v.pa_measuring = true; // elle charge la bobine avant le fichier
    CHECK(closed_by(v) == Refusal::measuring);
    v = heating;
    v.printing = false; // annulée pendant la chauffe
    CHECK(closed_by(v) == Refusal::busy);
    v = heating;
    v.mmu_active = false; // le T serait sauté sans que la fenêtre le voie
    CHECK(closed_by(v) == Refusal::busy);
}

TEST_CASE("changer de bobine : seul un départ ouvre la fenêtre") {
    Window w; // démarrage, reprise après une coupure de courant : open() n'est pas passé
    w.step(heating);
    CHECK(w.state() == Refusal::too_late);

    w.open(false); // fichier mono-outil, stylo, impression par l'USB
    w.step(heating);
    CHECK(w.state() == Refusal::too_late);

    w.open(true);
    w.close(Refusal::too_late); // fin de bobine avant le premier T
    w.step(heating);
    CHECK(w.state() == Refusal::too_late);

    w.open(true); // l'impression suivante
    w.step(heating);
    CHECK(w.state() == Refusal::none);
}
