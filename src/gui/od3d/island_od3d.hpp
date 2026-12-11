/// @file
/// OneDrop3D (F1, interface G) : la pastille « Dynamic Island » de l'en-tête, comme celle d'Apple (retour de
/// l'utilisateur, 21/11). Elle montre, par priorité (island_face_od3d.hpp) :
/// - un de nos processus (mesure du PA, débit, MPC, musique...) hors de son écran : son nom et son étape ;
///   la toucher rouvre son écran. Les machines Wait (origine, palpage) et Load_unload qu'il ouvre restent cachées ;
/// - l'impression en cours quand on a quitté l'écran Impression (UI-10) : la toucher y ramène ;
/// (les opérations du filament n'y sont plus : le bandeau d'état de l'en-tête les montre, T105) ;
/// - le « Patientez » de Prusa (origine G28, palpage G29) réduit par « Continuer en arrière-plan » : le toucher le rouvre ;
/// - la buse qui chauffe hors impression (préchauffage) : la toucher ouvre l'aperçu des températures.
/// Pas de fichier d'interface ici : l'en-tête (widgets_od3d) n'inclut que ce fichier léger.
#pragma once

#include "island_face_od3d.hpp"

#include <cstddef>
#include <cstdint>

namespace od3d::island {

/// Un de nos processus est en cours : la machine Wait qu'il ouvre reste dans la pastille
bool in_process();

// « Patientez » de Prusa (machine Wait), réductible (dialog_wait_od3d.hpp, DialogHandler)

/// La machine Wait s'ouvre : vrai si elle reste réduite (pendant un de nos processus, ou à la suite d'une attente
/// réduite, G29 enchaînant ses commandes)
bool wait_opens_minimized();

/// Le dialogue « Patientez » est réduit : DialogHandler le ferme, ou ne le rouvre pas
bool wait_minimized();

/// « Continuer en arrière-plan » ou la flèche du dialogue (DialogHandler le ferme au tour suivant, hors de ses événements)
void minimize_wait();

/// La machine Wait s'est arrêtée
void wait_end();

/// Texte de la pastille (traduit)
void text(const Face &face, char *buf, size_t size);

/// Ce que la pastille montre maintenant (lit l'imprimante et l'écran ouvert ; à appeler depuis l'interface)
Face face();

/// Toucher la pastille (ou la choisir à la molette et cliquer) : rouvre l'écran du processus, l'écran Impression, le
/// « Patientez » ou l'aperçu des températures
void activate();

} // namespace od3d::island
