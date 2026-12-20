// OneDrop3D : règles d'un départ demandé à l'écran (print_start_math_od3d.hpp)
#include <feature/od3d/print_start_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::print_start;
using marlin_server::PreviewSkipIfAble;
using marlin_server::ResetToolMapping;

TEST_CASE("od3d départ : seul « Associer les couleurs » impose l'association (PAGES-1)", "[od3d][print_start]") {
    CHECK(asks_mapping(PreviewSkipIfAble::preview, ResetToolMapping::yes)); // « Associer les couleurs »
    CHECK_FALSE(asks_mapping(PreviewSkipIfAble::preview, ResetToolMapping::no)); // « Réimprimer »
    for (const auto reset : { ResetToolMapping::yes, ResetToolMapping::no }) {
        CHECK_FALSE(asks_mapping(PreviewSkipIfAble::no, reset)); // aperçu de Prusa
        CHECK_FALSE(asks_mapping(PreviewSkipIfAble::tool_mapping, reset)); // « Imprimer »
        CHECK_FALSE(asks_mapping(PreviewSkipIfAble::all, reset)); // PrusaLink, Connect
    }
}

TEST_CASE("od3d départ : refusé pendant une autre opération, comme print_start() (PAGES-8)", "[od3d][print_start]") {
    CHECK(accepted(false, false, false)); // rien d'ouvert
    CHECK_FALSE(accepted(true, false, false)); // chargement masqué, « Patientez » réduit
    CHECK(accepted(true, true, false)); // aperçu ouvert par le réseau
    CHECK(accepted(true, false, true)); // impression finie : réimpression, autre fichier
}
