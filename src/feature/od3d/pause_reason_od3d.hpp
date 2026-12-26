/// @file
/// OneDrop3D (17/12) : la raison d'une pause, tant qu'elle dure (bandeau d'état, op_status_gui_od3d.cpp), et une ligne par
/// pause dans /usb/OD3D_PAUS.CSV : heure, raison, qui l'a demandée, commande en cours, position, état du MMU. Règles :
/// pause_reason_math_od3d.hpp. On regarde l'état de Prusa changer ; rien n'est commandé.
/// La ligne est écrite pendant la pause, l'imprimante au repos, jamais pendant un mouvement ; à la fin de l'impression
/// seulement si c'est la lecture de la clé qui a échoué.
#pragma once

#include "pause_reason_math_od3d.hpp"

#include <common/marlin_server_types/marlin_server_state.h>
#include <lang/texts_od3d.hpp>

namespace od3d::pause_reason {

/// marlin_client::print_pause, de toute tâche : retient laquelle demande la pause (« display » : le bouton de l'écran)
void asked();

/// Fil de Marlin, juste avant la pause de la sécurité collision (F38)
void note_collision();

/// Fil de Marlin, à chaque tour de cycle()
void step(marlin_server::State state);

/// Lisible de toute tâche. none : pas de pause, ou demandée avec le bouton
Reason shown();

/// msgid à traduire, et texte de la colonne « reason » du journal
texts::InFlash text(Reason reason);

} // namespace od3d::pause_reason
