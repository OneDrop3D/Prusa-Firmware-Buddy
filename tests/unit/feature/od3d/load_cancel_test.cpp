// OneDrop3D (T95) : « Annuler » pendant un chargement par le MMU (feature/od3d/load_cancel_od3d.hpp) : qui peut annuler,
// quand la tâche Marlin le voit, la série « Précharger tout », et l'appui sur un bouton du MMU qui arrête un
// préchargement (seulement pendant sa première avance vers le FINDA).
#include <feature/od3d/load_cancel_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::load_cancel;
using Feed = PreloadStop::Feed;

TEST_CASE("load_cancel : une opération, annulée puis finie", "[od3d][load_cancel]") {
    State s;
    CHECK_FALSE(s.available());
    CHECK_FALSE(s.request()); // rien en cours : rien à annuler
    CHECK_FALSE(s.cancelling());

    REQUIRE(s.begin(true, false));
    CHECK(s.available());
    CHECK_FALSE(s.requested());
    CHECK(s.request());
    CHECK(s.requested());
    CHECK(s.cancelling());
    CHECK(s.requested()); // reste vrai jusqu'à la fin : la tâche Marlin le relit à chaque étape sûre
    s.end();
    CHECK_FALSE(s.requested());
    CHECK_FALSE(s.cancelling());
    CHECK_FALSE(s.available());

    // L'opération suivante repart sans annulation
    REQUIRE(s.begin(true, false));
    CHECK_FALSE(s.requested());
    s.end();
}

TEST_CASE("load_cancel : jamais pendant une impression", "[od3d][load_cancel]") {
    State s;
    REQUIRE(s.begin(false, false)); // M701 d'une impression : elle se fait, sans « Annuler »
    CHECK_FALSE(s.available());
    CHECK_FALSE(s.request());
    CHECK_FALSE(s.requested());
    s.end();
}

TEST_CASE("load_cancel : « Précharger tout » annulé, les emplacements suivants ne bougent pas", "[od3d][load_cancel]") {
    State s;
    s.series(5);
    REQUIRE(s.begin(true, true)); // emplacement 1
    CHECK(s.request());
    s.end();
    CHECK(s.cancelling()); // la série continue d'être annulée
    for (int i = 2; i <= 5; ++i) {
        CHECK_FALSE(s.begin(true, true)); // sautés
        s.end();
    }
    CHECK_FALSE(s.cancelling());
    // Une opération lancée ensuite n'est pas touchée
    REQUIRE(s.begin(true, false));
    CHECK_FALSE(s.requested());
    s.end();
}

TEST_CASE("load_cancel : « Annuler » entre deux préchargements de la série", "[od3d][load_cancel]") {
    State s;
    s.series(3);
    REQUIRE(s.begin(true, true));
    s.end();
    CHECK(s.request()); // aucune opération en cours, mais il en reste deux
    CHECK_FALSE(s.begin(true, true));
    s.end();
    CHECK_FALSE(s.begin(true, true));
    s.end();
    REQUIRE(s.begin(true, false));
    CHECK_FALSE(s.requested());
    s.end();
}

TEST_CASE("load_cancel : une série non annulée se fait en entier ; une annulation d'avant ne compte pas", "[od3d][load_cancel]") {
    State s;
    REQUIRE(s.begin(true, false));
    CHECK(s.request());
    s.end(); // annulation vue, opération finie
    s.series(2);
    CHECK_FALSE(s.cancelling());
    CHECK(s.begin(true, true));
    s.end();
    CHECK(s.begin(true, true));
    s.end();
    CHECK(s.begin(true, true)); // la série est finie : une 3e commande n'en fait pas partie
    s.end();
}

TEST_CASE("load_cancel : appui sur un bouton du MMU pour arrêter un préchargement", "[od3d][load_cancel]") {
    SECTION("seulement pendant la première avance vers le FINDA, toutes les 500 ms") {
        PreloadStop p;
        CHECK_FALSE(p.press(Feed::idle, true, 0)); // la commande n'a pas commencé
        CHECK(p.press(Feed::to_finda, true, 100));
        CHECK_FALSE(p.press(Feed::to_finda, true, 200)); // pas avant 500 ms : un seul appui à la fois
        CHECK_FALSE(p.press(Feed::to_finda, true, 599));
        CHECK(p.press(Feed::to_finda, true, 600)); // le précédent a pu tomber pendant que le galet se serrait
        CHECK_FALSE(p.press(Feed::other, true, 1200)); // le MMU recule : arrêté
        CHECK_FALSE(p.press(Feed::to_finda, true, 2000)); // la 2e avance (contrôle) n'écoute pas les boutons
        CHECK_FALSE(p.press(Feed::other, true, 3000));
    }
    SECTION("pas d'annulation : jamais") {
        PreloadStop p;
        for (uint32_t t = 0; t < 3000; t += 100) {
            CHECK_FALSE(p.press(Feed::to_finda, false, t));
        }
    }
    SECTION("annulé après la première avance (filament déjà au FINDA) : jamais, le préchargement finit au repos") {
        PreloadStop p;
        CHECK_FALSE(p.press(Feed::to_finda, false, 0));
        CHECK_FALSE(p.press(Feed::other, true, 500));
        CHECK_FALSE(p.press(Feed::to_finda, true, 1000));
        CHECK_FALSE(p.press(Feed::other, true, 1500));
    }
    SECTION("un état avant la première avance ne la fait pas manquer") {
        PreloadStop p;
        CHECK_FALSE(p.press(Feed::other, true, 0)); // ex. galet qui se serre, avant le FINDA
        CHECK(p.press(Feed::to_finda, true, 100));
    }
    SECTION("seulement pendant un préchargement annulé, dans son opération") {
        State s;
        CHECK_FALSE(s.preload_press(Feed::to_finda, 0)); // rien en cours
        REQUIRE(s.begin(true, false)); // chargement jusqu'à la buse : son T n'écoute pas les boutons
        s.request();
        CHECK_FALSE(s.preload_press(Feed::to_finda, 0));
        s.end();
        REQUIRE(s.begin(true, true));
        CHECK_FALSE(s.preload_press(Feed::to_finda, 0)); // pas annulé
        s.request();
        CHECK(s.preload_press(Feed::to_finda, 600));
        s.end();
        CHECK_FALSE(s.preload_press(Feed::to_finda, 1200)); // fini
        REQUIRE(s.begin(true, true)); // le préchargement suivant repart de zéro
        s.request();
        CHECK(s.preload_press(Feed::to_finda, 1300));
        s.end();
    }
}
