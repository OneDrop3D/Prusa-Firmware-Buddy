/// @file
/// OneDrop3D (audit du 21/12) : une question à deux boutons avant d'agir, dans une feuille de nos écrans à la place
/// de la boîte de Prusa (ses boutons font 5 mm, et « Oui » n'y dit pas qu'il efface).
#pragma once

#include "ui_od3d.hpp"

#include <string_view_utf8.hpp>
#include <window_msgbox.hpp>

#include <optional>

namespace od3d {

/// Bloquante ; vrai si « Oui ». tone : danger (arrêter, effacer : « Oui » en rouge) et warning (risqué) mettent la molette
/// sur « Non » ; neutral, sur « Oui ». L'appui long, un balayage, un toucher au-dessus de la feuille ou une question de Prusa
/// qui arrive valent « Non ». yes, no : les mots des boutons, un verbe qui dit ce qu'il fait :
/// confirm(N_("Stop the print?"), style::Tone::danger, N_("Stop the print"), N_("Keep printing")) ; les textes traduits ici, pas
/// à chaque appel
[[nodiscard]] bool confirm(const char *question, style::Tone tone, const char *yes, const char *no);
/// La même, une question composée (_("…").formatted(…))
[[nodiscard]] bool confirm_composed(const string_view_utf8 &question, style::Tone tone, const char *yes, const char *no);

/// Une boîte de Prusa (MsgBoxWarning…) dans la même feuille (26/12) ; vide : trop longue, ou la mascotte, celle de Prusa s'ouvre
[[nodiscard]] std::optional<Response> message(const MsgBoxBuilder &box);

} // namespace od3d
