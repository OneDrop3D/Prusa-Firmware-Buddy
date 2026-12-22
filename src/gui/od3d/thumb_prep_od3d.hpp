/// @file
/// OneDrop3D (22/12, « les images ne chargent pas en même temps que la page ») : les images des G-code sont préparées avant
/// qu'on ouvre l'onglet, dès que la liste de la clé est lue (file_list) : clé branchée, fichier reçu, démarrage. Le fil de
/// l'interface décide (gui_step), la tâche de fond de Prusa lit et écrit (thumb_work), une tranche par travail de sa file.
///
/// Cette tâche sert aussi au départ d'une impression, à sa lecture, au MMU et aux journaux :
/// - entre deux tranches, ce qui attend dans la file passe devant ; un départ attend au pire la tranche en cours ;
/// - personne n'attend personne en rond : une tranche ne demande rien à Marlin ni à l'interface, qui ne l'attendent pas
///   (Marlin attend ses propres travaux, l'interface regarde is_active) ; elle prend le verrou de FatFs ou celui de la
///   LittleFS, jamais l'un pendant l'autre.
#pragma once

#include "thumb_reduce_od3d.hpp"

#include <cstdint>
#include <span>

namespace od3d::thumb_prep {

struct Want {
    const char *path; ///< dans /usb, noms courts
    uint32_t time, bytes; ///< date et taille du fichier (file_list, st_mtime, st_size), comme dans thumb_store::key
    ThumbSize size; ///< printing et home se préparent ensemble
};

/// À chaque tour de gui_loop : la liste de la clé d'abord, puis les images
void gui_step();

/// Ce que l'écran montre, le premier d'abord (8 au plus, copiés), avant tout le reste ; vide : plus rien. Remplace l'appel
/// d'avant ; sans effet s'il demande la même chose. Dès qu'un départ est demandé, plus rien, sauf une image printing une fois
/// l'impression partie et tant que rien n'est imprimé : à l'écran Impression de ne la demander qu'au début
void want(std::span<const Want> visible);

/// Un geste (doigt posé, cran de molette) : plus de nouvelle tranche pendant un instant
void pause();

uint32_t changes(); ///< +1 par fichier fini : ce que l'écran attend est peut-être là (thumb_store::state)

bool busy(); ///< une tranche écrit : ne pas lire /system

/// L'imprimante s'est arrêtée en pleine préparation d'une image (chien de garde, plantage) : plus aucune jusqu'au prochain
/// démarrage, elle reste utilisable. Tâche de l'interface
bool off();

} // namespace od3d::thumb_prep
