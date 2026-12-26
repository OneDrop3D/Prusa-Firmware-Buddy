/// @file
#pragma once

namespace od3d {

/// Les textes des écrans de Prusa passent dans notre police (prusa_text_od3d.cpp). Pas avant la fin du démarrage, ni sur l'écran
/// d'un plantage : lui garde le dessin de Prusa, qui ne demande rien
void take_prusa_texts();

} // namespace od3d
