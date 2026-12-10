/// OneDrop3D (T110) : changement de page « éclair » (transition_od3d.hpp) : quand l'écran s'éteint, et le plafond du noir
#include <gui/od3d/transition_od3d.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>

using namespace od3d::transition;

TEST_CASE("od3d transition: dark only for a whole new page in Flash mode, never asleep") {
    int dark_count = 0;
    for (const Mode mode : { Mode::flash, Mode::direct }) {
        for (const bool armed : { false, true }) {
            for (const bool whole : { false, true }) {
                for (const bool asleep : { false, true }) {
                    const bool expected = mode == Mode::flash && armed && whole && !asleep;
                    CHECK(wants_dark(mode, armed, whole, asleep) == expected);
                    dark_count += wants_dark(mode, armed, whole, asleep);
                }
            }
        }
    }
    CHECK(dark_count == 1); // un seul cas sur 16

    CHECK(wants_dark(Mode::flash, true, true, false));
    CHECK_FALSE(wants_dark(Mode::flash, false, true, false)); // premier écran après le démarrage, écran d'erreur
    CHECK_FALSE(wants_dark(Mode::flash, true, false, false)); // redessin partiel, dialogue
    CHECK_FALSE(wants_dark(Mode::flash, true, true, true)); // veille
    CHECK_FALSE(wants_dark(Mode::direct, true, true, false)); // réglage « Directe »
    CHECK_FALSE(wants_dark(Mode(2), true, true, false)); // valeur inconnue dans le fichier de réglages : pas de noir
}

TEST_CASE("od3d transition: the cap relights at 600 ms, across the tick wrap-around") {
    CHECK(cap_ms == 600);
    CHECK_FALSE(over_cap(1000, 1000));
    CHECK_FALSE(over_cap(1000 + cap_ms - 1, 1000)); // juste avant
    CHECK(over_cap(1000 + cap_ms, 1000)); // au plafond
    CHECK(over_cap(1000 + cap_ms + 1, 1000)); // après
    CHECK(over_cap(UINT32_MAX, 0));

    // Les tics reviennent à zéro tous les 49 jours
    const uint32_t since = UINT32_MAX - 100;
    CHECK_FALSE(over_cap(since + 100, since)); // juste avant le retour à zéro
    CHECK_FALSE(over_cap(since + cap_ms - 1, since)); // après le retour à zéro, sous le plafond
    CHECK(over_cap(since + cap_ms, since));
    CHECK(over_cap(since + cap_ms + 50, since));
}
