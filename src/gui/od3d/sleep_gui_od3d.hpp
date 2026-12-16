/// @file
/// OneDrop3D (F39) : mode veille côté interface (logique : feature/od3d/sleep_math_od3d.hpp ; coupures :
/// feature/od3d/sleep_od3d.hpp ; réglages : screen_sleep_od3d.hpp).
///
/// Écran éteint : écran peint en noir, plus aucun dessin ; le rétroéclairage passe à 0 par LEDManager (qui lit
/// screen_off() : la veille gagne sur la « Luminosité de l'écran » et l'« Atténuation de l'écran » de Prusa). Au réveil,
/// la luminosité réglée revient et tout l'écran courant (dialogues compris) est redessiné.
#pragma once

#include <cstdint>
#include <window_types.hpp>

namespace od3d::sleep {

/// gui_loop, avant le dessin : relève l'imprimante, s'endort ou se réveille, éteint ou rallume
void gui_step();

/// Molette (gui.cpp) : retire la part du geste qui réveille l'écran (cran, appui jusqu'au relâchement)
void filter_knob(int32_t &encoder_diff, bool &is_btn, BtnState_t btn);

/// Toucher (gui.cpp). @return avalé : il a réveillé l'écran
bool swallow_touch();

/// Écran éteint : rien n'est dessiné
bool screen_off();

/// « Mettre en veille maintenant ». @return false : imprimante occupée
bool sleep_now();

/// Retour du 16/12 : écran et lumières éteints pendant l'impression (appui long de la molette sur l'accueil ou l'écran
/// Impression) ; l'impression continue. @param from_button l'appui long : son relâchement
/// n'allume pas. @return false : pas d'impression
bool dim_now(bool from_button);

} // namespace od3d::sleep
