/// OneDrop3D (interface G) : toucher, défilement et balayage de retour (gesture_od3d.hpp)
#include <gui/od3d/gesture_od3d.hpp>
#include <catch2/catch_test_macros.hpp>

using od3d::gesture::classify;
using E = GUI_event_t;

TEST_CASE("od3d gesture: a tap stays a tap, even when the finger rolls a little (T169a)") {
    CHECK(classify(0, 0, 80) == E::TOUCH_CLICK);
    CHECK(classify(4, 0, 80) == E::TOUCH_CLICK); // le doigt roule sur un grand bloc : toujours un toucher
    CHECK(classify(-9, 9, 80) == E::TOUCH_CLICK); // 9 px sur chaque axe au plus (H17-1 : pas de trou avant le défilement)
    CHECK(classify(0, 9, 2000) == E::TOUCH_CLICK); // appui lent : la durée ne compte pas
    CHECK(classify(12, 0, 80) == E::_count); // plus loin : rien, surtout pas un retour
    CHECK(classify(0, 10, 80) == E::TOUCH_SWIPE_DOWN); // défilement dès 10 px, la fiche de bobine aussi (pull::grab_min)
    CHECK(classify(0, 12, 300) == E::TOUCH_SWIPE_DOWN); // défilement inchangé (10 px)
    static_assert(od3d::gesture::click_max < od3d::gesture::pull::grab_min);
}

TEST_CASE("od3d gesture: vertical list scroll is never a back swipe") {
    CHECK(classify(0, 40, 900) == E::TOUCH_SWIPE_DOWN);
    CHECK(classify(20, -40, 200) == E::TOUCH_SWIPE_UP); // défilement un peu de travers
    CHECK(classify(70, 90, 200) == E::_count); // en diagonale : ni défilement ni retour
}

TEST_CASE("od3d gesture: back swipe needs 60 px, mostly horizontal, under 600 ms") {
    CHECK(classify(60, 0, 300) == E::TOUCH_SWIPE_RIGHT);
    CHECK(classify(-120, 20, 250) == E::TOUCH_SWIPE_LEFT);
    CHECK(classify(200, 30, 599) == E::TOUCH_SWIPE_RIGHT);
    CHECK(classify(59, 0, 300) == E::_count); // trop court (Prusa : 10 px suffisaient)
    CHECK(classify(120, 0, 600) == E::_count); // trop lent : un curseur qu'on tire
    CHECK(classify(100, 51, 200) == E::_count); // trop penché
}

TEST_CASE("od3d gesture: the spool sheet is grabbed only by a downward drag") {
    using namespace od3d::gesture::pull;
    CHECK_FALSE(grabs(0, 9)); // encore un toucher (ou un bouton)
    CHECK(grabs(0, 10));
    CHECK(grabs(-5, 10));
    CHECK_FALSE(grabs(10, 10)); // en diagonale : peut-être un balayage de retour
    CHECK_FALSE(grabs(40, 20)); // balayage de côté : il ferme la fiche par lui-même
    CHECK_FALSE(grabs(0, -30)); // vers le haut : rien
}

TEST_CASE("od3d gesture: the pulled sheet follows the finger, closes from a third, else springs back") {
    using namespace od3d::gesture::pull;
    constexpr int16_t height = 206, max = 194; // fiche de bobine (y 114 à 320), bord arrondi de 12 px visible
    CHECK(offset(-20, max) == 0); // jamais au-dessus de sa place
    CHECK(offset(50, max) == 50);
    CHECK(offset(400, max) == max);
    CHECK_FALSE(closes(68, height));
    CHECK(closes(69, height)); // un tiers de 206
    CHECK(closes(max, height));

    // Remontée depuis juste avant le tiers : 4 images à 25 images/s, toujours plus haut, jusqu'à sa place
    int16_t at = 68;
    int frames = 0;
    while (at > 0) {
        const int16_t next = spring(at);
        REQUIRE(next < at);
        at = next;
        ++frames;
    }
    CHECK(frames == 4);
    CHECK(frames * frame_ms <= 160);
    CHECK(frame_ms >= 40); // ≤ 25 images/s
}

TEST_CASE("od3d gesture: a touch laid down before a screen or dialog change is not given to the new one") {
    od3d::gesture::ScreenEpoch e;
    e.changed(); // l'écran A s'ouvre
    e.drawn(); // puis il est dessiné
    uint32_t posed = e.at_touch_down();
    CHECK(e.still(posed)); // A visible, rien n'a changé : le toucher est remis
    // Le premier appui ouvre « Êtes-vous sûr ? » (un dialogue) ; le second, à l'aveugle, est posé pendant son dessin
    e.changed();
    posed = e.at_touch_down(); // pendant le dessin, l'écran montre encore A
    e.drawn();
    CHECK_FALSE(e.still(posed)); // jeté : il visait A, pas la question
    // Posé une fois la question dessinée : remis
    posed = e.at_touch_down();
    CHECK(e.still(posed));
    // Posé sur la question, qui se ferme avant le lever du doigt : jeté
    e.changed();
    e.drawn();
    CHECK_FALSE(e.still(posed));
    // Le doigt posé avant un nouvel écran, levé après son dessin : jeté
    posed = e.at_touch_down();
    e.changed();
    e.drawn();
    CHECK_FALSE(e.still(posed));
}
