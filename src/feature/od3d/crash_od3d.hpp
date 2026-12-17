/// @file
/// OneDrop3D : plantages et écrans d'erreur (doc/od3d/ERREURS.md). La logique pure est dans crash_math_od3d.hpp.
#pragma once

namespace od3d::crash {

/// Le message en flash est valable et n'a pas encore été affiché
bool message_fresh();

/// Démarrage sur l'écran d'erreur, avant de le lancer : un vidage neuf sans message neuf en reçoit un vrai (cause et
/// adresse du défaut), pour l'écran, Connect et nos rapports
void prepare_message();

/// Son de l'écran d'erreur, selon le message en flash et le mode Silencieux de Prusa ; step() à chaque LOOP, mute() à la
/// molette. Tâche d'affichage seulement
void sound_start();
void sound_step();
void sound_mute();
bool sound_on(); ///< l'alarme ou ses rappels : la molette les coupe

} // namespace od3d::crash
