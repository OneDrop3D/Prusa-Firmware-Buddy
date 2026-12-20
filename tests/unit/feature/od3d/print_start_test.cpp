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
