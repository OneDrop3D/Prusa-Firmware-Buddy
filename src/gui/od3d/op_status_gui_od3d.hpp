/// @file
/// OneDrop3D (T113) : l'état des opérations sur le filament, lu de la machine Load_unload de Prusa (partie pure :
/// feature/od3d/op_status_od3d.hpp). Une seule source, qu'un écran soit ouvert ou non : l'action en cours, son étape,
/// et la dernière action échouée. Lit et répond, n'ouvre jamais d'écran.
#pragma once

#include <feature/od3d/op_status_od3d.hpp>
#include <fsm/filament_change_phases.hpp>

namespace od3d::op_status {

/// Ce que Prusa attend dans cette phase : fix pour une erreur, answer s'il existe une réponse autre que « Stop »
Need need_of(PhasesLoadUnload phase);

/// gui_loop, toutes les 50 ms : relit la machine Load_unload. Ne répond jamais, n'ouvre rien.
void gui_step();

/// L'opération en cours (active == false : rien)
const Sample &now();

/// La dernière action échouée (shown() == false : rien)
const Failure &failure();

/// Change à chaque changement de now() ou de failure()
uint8_t serial();

/// L'utilisateur a refermé l'échec
void dismiss_failure();

/// L'opération en cours peut être annulée : « Stop » de Prusa, sinon notre « Annuler » (T95)
bool can_cancel();
void cancel();

/// Réponse à la phase en cours (question, erreur)
void respond(Response response);

} // namespace od3d::op_status
