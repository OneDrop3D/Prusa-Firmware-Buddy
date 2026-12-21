/// @file
/// OneDrop3D (audit du 21/12) : une question « Oui » ou « Non » avant d'agir, dans une feuille de nos écrans à la place
/// de la boîte de Prusa (ses boutons font 5 mm, et « Oui » n'y dit pas qu'il efface).
#pragma once

#include "style_od3d.hpp"

#include <string_view_utf8.hpp>

namespace od3d {

/// Bloquante ; vrai si « Oui ». tone : danger (arrêter, effacer : « Oui » en rouge) et warning (risqué) mettent la molette
/// sur « Non » ; neutral, sur « Oui ». L'appui long, un balayage, un toucher au-dessus de la feuille ou une question de Prusa
/// qui arrive valent « Non ».
[[nodiscard]] bool confirm(const string_view_utf8 &question, style::Tone tone = style::Tone::neutral);

} // namespace od3d
