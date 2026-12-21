/// @file
/// OneDrop3D (T234) : M2032, origine X/Y vérifiée pendant l'impression (feature/od3d/origin_check_od3d.hpp).
#include "PrusaGcodeSuite.hpp"

#include <feature/od3d/origin_check_od3d.hpp>

/** \addtogroup G-Codes
 * @{
 */

/**
 *### M2032: OneDrop3D — origine X/Y vérifiée
 *
 * Internal GCode : demandé par l'impression elle-même, en mode Soigné, toutes les 20 couches. Ailleurs, ne fait rien.
 *
 *#### Usage
 *
 *    M2032
 */
void PrusaGcodeSuite::M2032() {
    od3d::origin_check::run();
}

/** @}*/
