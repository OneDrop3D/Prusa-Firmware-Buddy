/// @file
/// OneDrop3D : les 7 pages de référence (page_demo_od3d.hpp) dans le banc d'images, dans les 3 thèmes, avec les
/// vérifications du banc (redessin partiel, hauteur des bandes, tas plein, contraste, coût), et leurs variantes : bandeau
/// d'état dans l'en-tête et sur l'écran Impression, feuilles de la question et de l'échec ; puis les variantes que
/// l'utilisateur a écartées (11/12 : il a choisi A, B, A), pour comparer.
#include "banc.hpp"

#include <gui/od3d/page_demo_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d;

TEST_CASE("od3d banc: reference pages") {
    banc::page("1-accueil", demo::draw_home, demo::demo_home());
    banc::page("1-accueil-occupe", demo::draw_home, demo::demo_home_busy());
    banc::page("2-imprimer", demo::draw_files, demo::demo_files());
    banc::page("3-impression", demo::draw_print, demo::demo_print());
    banc::page("3-impression-occupe", demo::draw_print, demo::demo_print_busy());
    banc::page("3-impression-echec", demo::draw_print, demo::demo_print_failed());
    banc::page("4-reglages", demo::draw_settings, demo::demo_settings());
    banc::page("4-reglages-question", demo::draw_settings, demo::demo_settings_ask());
    banc::page("4-reglages-echec", demo::draw_settings, demo::demo_settings_failed());
    banc::page("5-liste", demo::draw_list, demo::demo_list());
    banc::page("6-calibration", demo::draw_calibration, demo::demo_calibration());
    banc::page("7-atelier", demo::draw_workshop, demo::demo_workshop());
    banc::page("7-atelier-question", demo::draw_workshop, demo::demo_workshop_ask());
}

TEST_CASE("od3d banc: reference pages, the variants not chosen") {
    style::choices = { .selection_notch = true, .section_rule = true, .card_edge = true }; // B, A, B
    banc::page("ecartes-4-reglages", demo::draw_settings, demo::demo_settings());
    banc::page("ecartes-5-liste", demo::draw_list, demo::demo_list());
    banc::page("ecartes-1-accueil", demo::draw_home, demo::demo_home());
    style::choices = {};
}
