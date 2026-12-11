/// @file
/// OneDrop3D : où va l'assistant de calibration après les tests à l'accéléromètre (UI-42, UI-43). Règle pure, testée
/// (tests/unit/feature/od3d/assistant_flow_test.cpp) ; l'écran : screen_calib_assistant_od3d.cpp
#pragma once

#include <cstdint>

namespace od3d::assistant_flow {

/// Ce que l'assistant sait de l'accéléromètre à fixer sur la buse (et de la chaussette retirée avant lui)
enum class Accel : uint8_t {
    unknown, ///< rien demandé ni confirmé depuis le démarrage : une coupure a pu arriver pendant ses tests
    asked, ///< une étape a demandé de retirer la chaussette ou de le fixer, qu'elle ait été faite ou passée
    removed, ///< « C'est fait » de l'étape « Retirez l'accéléromètre »
};

enum class Next : uint8_t {
    detach, ///< « Retirez l'accéléromètre » (et remettez la chaussette) : rien ne chauffe avant « C'est fait »
    summary, ///< le bilan
    bed, ///< « Plateau vide et propre ? »
    run, ///< les tests qui chauffent ou extrudent
};

/// Après la partie à l'accéléromètre, faite, passée (« Passer ») ou annulée :
/// - fin de session (annulée, ou plus rien à faire) : le retrait d'abord s'il a été demandé ;
/// - sinon, rien qui chauffe ou extrude tant que le retrait n'est pas confirmé : demandé, ou inconnu avec un
///   accéléromètre déclaré (declared) ;
/// - puis le plateau s'il sert et n'a pas été confirmé avec le retrait (bed_checked), puis les tests.
constexpr Next after_accel(Accel accel, bool declared, bool cancelled, bool rest, bool rest_on_bed, bool bed_checked) {
    if (cancelled || !rest) {
        return accel == Accel::asked ? Next::detach : Next::summary;
    }
    if (accel == Accel::asked || (accel == Accel::unknown && declared)) {
        return Next::detach;
    }
    return rest_on_bed && !bed_checked ? Next::bed : Next::run;
}

} // namespace od3d::assistant_flow
