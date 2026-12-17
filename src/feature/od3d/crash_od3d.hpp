/// @file
/// OneDrop3D : plantages et écrans d'erreur (doc/od3d/ERREURS.md). La logique pure est dans crash_math_od3d.hpp.
#pragma once

namespace od3d::crash {

/// Le message en flash est valable et n'a pas encore été affiché
bool message_fresh();

/// Démarrage sur l'écran d'erreur, avant de le lancer : un vidage neuf sans message neuf en reçoit un vrai (cause et
/// adresse du défaut), pour l'écran, Connect et nos rapports
void prepare_message();

} // namespace od3d::crash
