/// @file
/// OneDrop3D : places et textes de l'écran d'erreur de Prusa (screen_error.cpp) sur l'écran de 480 × 320, et nos textes.
/// Chez Prusa, un plantage y perdait la fin de sa description, son message et son numéro de ligne. Les textes y tiennent
/// dans nos 7 langues : tests/unit/feature/od3d/error_layout_test.cpp (doc/od3d/ERREURS.md)
#pragma once

#include <Rect16.h>
#include <i18n.h>

#include <cstddef>

namespace od3d::error_layout {

// style-debut: écran de Prusa, hors de nos pages et de leur grille ; ses fenêtres gardent leurs places
// Petite police (9 × 16) partout, sauf le titre : 32 caractères par ligne à gauche du QR code
inline constexpr Rect16 description { 30, 85, 290, 144 }; ///< erreur de Prusa : 9 lignes
inline constexpr Rect16 crash_description { 30, 85, 290, 64 }; ///< plantage : 4 lignes, puis le message technique
inline constexpr Rect16 crash_message { 30, 151, 290, 80 }; ///< 5 lignes : un message entier (139 caractères)
inline constexpr Rect16 mute { 30, 233, 420, 16 };
inline constexpr Rect16 scan_me { 337, 190, 126, 20 }; ///< centré sous le QR code
inline constexpr Rect16 help { 30, 250, 240, 20 };
inline constexpr Rect16 version { 270, 250, 180, 20 };
inline constexpr Rect16 link { 30, 270, 256, 20 };
inline constexpr Rect16 model { 290, 270, 160, 20 };
inline constexpr Rect16 debug { 30, 290, 420, 20 };
/// « STACK_OVF » ou « BSOD » et un titre de 39 caractères, zéro final compris ; 46 caractères à l'écran
inline constexpr size_t debug_size = 50;

static_assert(crash_description.Bottom() < crash_message.Top() && crash_message.Bottom() < mute.Top() && description.Bottom() < mute.Top() && mute.Bottom() < help.Top());
// style-fin
static_assert(help.Right() < version.Left() && link.Right() < model.Left() && description.Right() < scan_me.Left());

inline constexpr const char *txt_crash = texts::InFlash(N_("The firmware crashed. The heaters are off. Press reset, or turn the printer off and on again."));
inline constexpr const char *txt_mute = texts::InFlash(N_("Knob: mute the sound"));

} // namespace od3d::error_layout
