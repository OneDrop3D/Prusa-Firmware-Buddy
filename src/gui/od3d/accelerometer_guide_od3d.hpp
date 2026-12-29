/// @file
/// OneDrop3D (ACC-1), côté écran : commun aux écrans des vitesses critiques (F22) et de l'amortissement
/// (F33).
/// - un test à l'accéléromètre a été refusé sans bouger parce qu'il ne répond pas (feature/od3d/accelerometer_od3d.hpp) ;
/// - jamais d'origine accéléromètre fixé (retour du 23/11 : « il demande de mettre l'accéléromètre et après il fait un
///   homing avec le plateau ») : sans origine, « Démarrer » la prend d'abord, puis l'écran demande de le fixer ; tant que
///   l'écran est ouvert, les moteurs restent alimentés.
/// Et, pour tous les écrans de mesure migrés (T107, page_calibrations_od3d.hpp) : les gardes avant de lancer une mesure,
/// la note et le bouton d'action du pied.
#pragma once

#include "page_calibrations_od3d.hpp"
#include "page_screen_od3d.hpp"

#include <feature/od3d/accelerometer_od3d.hpp>
#include <feature/od3d/sleep_od3d.hpp>
#include <limits>
#include <span>
#include <string_view_utf8.hpp>

namespace od3d {

/// Demande de fixer l'accéléromètre sur la buse et de le brancher. Vrai pour « Réessayer » (l'écran relance alors sa
/// mesure, qui revérifie l'accéléromètre avant tout mouvement) ; faux pour « Annuler ».
bool ask_accelerometer_retry();

/// Il vient de lâcher ou ne répond pas : la vraie raison (accel::diagnose()) et quoi faire ; un titre, puis le reste
string_view_utf8 accelerometer_fault(StringViewUtf8ParamBase &params);

/// Un écran demande de fixer l'accéléromètre sur la buse ; il en est retiré (accel::mounted)
void accelerometer_asked();
void accelerometer_removed();

/// Avant de chauffer, de prendre l'origine ou d'imprimer : vrai si l'accéléromètre n'est pas sur la buse. Sinon le demande
/// (« Non » d'office) ; « Oui » vaut le « C'est fait » de l'assistant
[[nodiscard]] bool accelerometer_off_nozzle();
/// Boucle de l'interface : pose la même question quand elle est due (accel::question_due)
void accelerometer_step();
/// Fin d'une mesure lancée depuis son écran : une note rappelle de le retirer ; jusque-là, l'imprimante refuse aussi les
/// impressions à distance, qui n'ont pas d'écran pour poser la question (audit du 22/12, n° 30)
void accelerometer_reminder();

/// Ce que dit l'écran tant que l'origine manque (msgid) : « Démarrer prend d'abord l'origine », ou « origine en cours » ;
/// nullptr si elle est faite (l'écran demande alors de fixer l'accéléromètre)
const char *accelerometer_homing_text();

/// « Démarrer » : vrai si l'origine est faite (la mesure peut partir) ; sinon la prend (M1989 H : chauffe coupée,
/// origine, tête au centre), accéléromètre pas encore fixé, et rend faux
bool accelerometer_homed_or_home();

/// Membre des écrans à l'accéléromètre : moteurs tenus tant que l'écran est ouvert (od3d::sleep::hold_motors) ; quitté, il demande
/// si l'accéléromètre est retiré, sinon la prochaine impression à distance serait refusée
struct AccelerometerMotorHold {
    AccelerometerMotorHold() { sleep::hold_motors(true); }
    ~AccelerometerMotorHold() {
        sleep::hold_motors(false);
        accel::ask_soon();
    }
    AccelerometerMotorHold(const AccelerometerMotorHold &) = delete;
    AccelerometerMotorHold &operator=(const AccelerometerMotorHold &) = delete;
};

// ---- Écrans de mesure ----

/// Les gardes avant de lancer une mesure (9 écrans) : pas pendant une impression (« Pas pendant une impression. ») ; pas
/// derrière un G-code en cours (CALIB-9 : elle partirait seule plus tard) ; buse et sa consigne pas au-dessus de
/// max_nozzle_c (« Laissez la buse refroidir sous 50 °C… ») ; sans max_nozzle_c, la mesure chauffe : accéléromètre retiré.
/// Montre la raison et rend faux
bool may_start_measure(float max_nozzle_c = std::numeric_limits<float>::infinity());

/// Une mesure tourne, la nôtre ou une autre (série de l'assistant comprise) : « Démarrer » s'éteint partout (n° 111)
bool measure_running();

/// La note : text copié dans buffer (la page le coupe en lignes), avec son ton ;
/// marque la note
void show_note(ui::Targets &screen, MeasureFoot &foot, std::span<char> buffer, const string_view_utf8 &text, style::Tone tone = style::Tone::neutral,
    bool busy = false, int8_t percent = -1);

/// Pourquoi une mesure est éteinte : une impression, une autre mesure (busy) ou l'assistant en cours, sinon reason
const char *why_off(bool busy, const char *reason = nullptr);

/// Le bouton i du pied actif ou non (sa cible aussi) ; marque le bouton s'il change. reason : pourquoi il est éteint, dit à
/// son toucher (ui::Zone::enable)
void enable_button(ui::Targets &screen, MeasureFoot &foot, ui::Zone &zone, uint8_t i, bool enabled, const char *reason = nullptr);

/// L'action, en colonne 0 : msgid et son icône (primary), « Annuler » (outline) pendant la mesure (busy) ; actif ou non ;
/// marque le bouton s'il change ; reason : pourquoi il est éteint (d'office : une impression ou une autre mesure)
void show_action(ui::Targets &screen, MeasureFoot &foot, ui::Zone &zone, bool busy, bool enabled, const char *msgid, const img::Resource *icon, const char *reason = nullptr);

/// « Annuler » vient d'être confirmé (confirm_stop_measure) : le bouton dit « Annulation... » jusqu'à la fin de la mesure (19/12 :
/// rien ne montrait que l'arrêt était pris, il ne vaut qu'à la fin de l'étape)
void stop_asked();

/// L'anneau de la note tourne pendant une mesure dont l'avancement est inconnu : sa position suit l'heure
void spin_note(ui::Targets &screen, ui::Chrome &chrome, const MeasureFoot &foot);

} // namespace od3d
