/// @file
/// OneDrop3D : plantages et écrans d'erreur (doc/od3d/ERREURS.md). La logique pure est dans crash_math_od3d.hpp.
#pragma once

#include <cstdint>

namespace od3d::crash {

struct Report;

/// Le message en flash est valable et n'a pas encore été affiché
bool message_fresh();

/// Démarrage sur l'écran d'erreur, avant de le lancer : un vidage neuf sans message neuf en reçoit un vrai (cause et
/// adresse du défaut), pour l'écran, Connect et nos rapports. L'heure et la version sont notées à côté du message
void prepare_message();

/// Démarrage normal, avant les tâches : y a-t-il une erreur à rapporter ?
void init();

/// La dernière erreur, gardée en flash jusqu'à la suivante. Toute tâche
bool has_report();
bool load_report(Report &report);

/// À appeler à chaque LOOP de l'accueil quand la clé est libre (ni impression, ni transfert) : ajoute l'erreur à
/// /usb/OD3D_ERR.TXT, une seule fois. mount : numéro du montage de la clé ; un seul essai par montage. Tâche d'affichage
void usb_step(uint16_t mount);

/// Son de l'écran d'erreur, selon le message en flash et le mode Silencieux de Prusa ; step() à chaque LOOP, mute() à la
/// molette. Tâche d'affichage seulement
void sound_start();
void sound_step();
void sound_mute();
bool sound_on(); ///< l'alarme ou ses rappels : la molette les coupe

} // namespace od3d::crash
