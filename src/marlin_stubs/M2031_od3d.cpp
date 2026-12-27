/// @file
/// OneDrop3D (T226) : M2031, essuyeur de buse (feature/od3d/wiper_od3d.hpp).
#include "PrusaGcodeSuite.hpp"

#include <feature/od3d/wiper_od3d.hpp>
#include <gcode/parser.h>

/** \addtogroup G-Codes
 * @{
 */

/**
 *### M2031: OneDrop3D — essuyeur de buse
 *
 * Internal GCode (menu « Essuyeur de buse » de OneDrop3D)
 *
 *#### Usage
 *
 *    M2031 [S<n>] [P]
 *
 *#### Parameters
 *
 * - `S` - 0 : nettoie (défaut ; sans `P`, le plateau doit être vide, le menu le demande) ; garde la place de la buse : 1 premier coin, 2 coin opposé, 3 hauteur du contact, 4 milieu
 *         d'une rangée ; 5 : oublie les rangées ; 6 : libère X et Y ; 7 : mesure où la tête a été posée à la main ; 8 : relève
 *         la place de la buse pour l'assistant
 * - `P` - nettoyage demandé par l'impression elle-même (toutes les N couches)
 */
void PrusaGcodeSuite::M2031() {
    using od3d::wiper::Action;
    const uint8_t s = parser.byteval('S', 0);
    if (s < uint8_t(Action::count)) {
        od3d::wiper::run(Action(s), parser.seen('P'));
    }
}

/** @}*/
