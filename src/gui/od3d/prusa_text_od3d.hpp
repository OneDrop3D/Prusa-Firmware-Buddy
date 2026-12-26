/// @file
#pragma once

#include <cstdint>
#include <string_view_utf8.hpp>

namespace od3d {

/// Les textes des écrans de Prusa passent dans notre police (prusa_text_od3d.cpp). Pas avant la fin du démarrage, ni sur l'écran
/// d'un plantage : lui garde le dessin de Prusa, qui ne demande rien
void take_prusa_texts();

/// La largeur d'un texte court dans notre police : les valeurs du bas de ses assistants sont mesurées avant d'être peintes
uint16_t prusa_text_width(const string_view_utf8 &text);

} // namespace od3d
