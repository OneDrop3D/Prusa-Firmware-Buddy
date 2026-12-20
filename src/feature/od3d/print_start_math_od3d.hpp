/// @file
/// OneDrop3D (20/12) : règles d'un départ demandé à l'écran. Pur (testé dans tests/unit/feature/od3d).
#pragma once

#include <marlin_events.h>

namespace od3d::print_start {

/// PAGES-1 : « Associer les couleurs » veut l'écran d'association même quand le bon filament est déjà dans la buse.
/// La réimpression saute les mêmes écrans mais garde l'association de l'impression d'avant : rien à demander
constexpr bool asks_mapping(marlin_server::PreviewSkipIfAble skip, marlin_server::ResetToolMapping reset) {
    return skip == marlin_server::PreviewSkipIfAble::preview && reset == marlin_server::ResetToolMapping::yes;
}

/// PAGES-8 : marlin_server::print_start() refuse, sans rien dire, tant qu'une autre machine à états est ouverte ; sauf
/// l'aperçu d'une impression ou une impression finie
constexpr bool accepted(bool any_fsm, bool preview, bool printing) {
    return !any_fsm || preview || printing;
}

} // namespace od3d::print_start
