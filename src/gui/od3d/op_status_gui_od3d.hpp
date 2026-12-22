/// @file
/// OneDrop3D (T113) : l'état des opérations sur le filament, lu de la machine Load_unload de Prusa (partie pure :
/// feature/od3d/op_status_od3d.hpp). Une seule source, qu'un écran soit ouvert ou non : l'action en cours, son étape,
/// et la dernière action échouée. Lit et répond, n'ouvre jamais d'écran. T105 : ses textes (bandeau d'état, feuilles,
/// écran d'erreur) et les bips des phases où Prusa attend l'utilisateur sont ici, une seule fois pour tous les écrans.
#pragma once

#include <feature/od3d/op_status_od3d.hpp>
#include <fsm/filament_change_phases.hpp>
#include <span>

namespace od3d::op_status {

/// Ce que Prusa attend dans cette phase : fix pour une erreur, answer s'il existe une réponse autre que « Stop »
Need need_of(PhasesLoadUnload phase);

/// gui_loop, toutes les 50 ms : relit la machine Load_unload, et sonne quand Prusa appelle l'utilisateur (les bips de
/// ScreenFilamentChange). Ne répond jamais, n'ouvre rien.
void gui_step();

/// L'opération en cours (active == false : rien)
const Sample &now();

/// La dernière action échouée (shown() == false : rien)
const Failure &failure();

/// L'impression est en pause, sa raison est dans text() (pause_reason_od3d.hpp) : elle passe avant un échec d'avant, et
/// après une opération en cours, sauf si c'est elle que le MMU ne finit pas
bool shows_pause();

/// Change à chaque changement de now(), de failure() ou de la raison de la pause
uint8_t serial();

/// La feuille de l'échec : ce qui est arrivé et quoi faire (le texte de l'erreur), « Pendant : étape », le lien d'aide ;
/// 280 octets au plus, 6 lignes de 47 caractères
void failure_text(std::span<char> out);

/// L'utilisateur a refermé l'échec
void dismiss_failure();

/// L'opération en cours peut être annulée : « Stop » de Prusa, sinon notre « Annuler » (T95)
bool can_cancel();
/// UI-01 : répond pour la phase de l'instant ; ce qui ne s'annule pas est refusé, et le bandeau le dit
void cancel();
/// UI-02 : pendant la purge, le bouton ne finit que la purge (le filament reste chargé) : il dit « Arrêter la purge » (F43)
bool cancel_is_purge();

/// Réponse à la phase en cours (question, erreur) ; « Stop » vaut annulation, ou arrêt depuis l'erreur (l'échec reste)
void respond(Response response);

/// Une phase où Prusa appelle l'utilisateur sans lui poser de question (« Assurez-vous que le filament est inséré ») :
/// elle ouvre la feuille comme une question, pour qu'on lise la consigne en entier
bool calls_user(uint16_t phase);

/// Nom court d'une étape (bandeau, « Pendant : »), msgid à traduire ; nullptr : sans texte
const char *step_text(uint16_t phase);

/// La consigne entière d'une question de Prusa (feuille, écran) ; ailleurs le nom de l'étape
const char *instruction_text(uint16_t phase);

/// Le libellé d'une réponse de Prusa dans nos feuilles et notre écran d'erreur, msgid à traduire : les nôtres, en
/// minuscules comme nos boutons (ceux de Prusa sont en capitales : « OUI », « RÉESSAYER ») ; une réponse rare garde le sien.
/// phase : la question posée, pour qu'un bouton dise ce qu'il fait (« Il est sorti », pas « Oui »)
const char *response_text(Response response, uint16_t phase = 0);

/// Nom court et traduit d'une action : « Chargement 2 », « Changement d'outil »… (INDX : le numéro de la tête)
void action_text(std::span<char> out, Action action, uint8_t slot);

/// Le texte du bandeau, traduit : « action · étape » de l'opération en cours (« action · Annulation... » quand on
/// l'annule), « Pause · demandée par le fichier », « Échec : action · étape » d'une erreur en cours ou de la dernière
/// action échouée ; vide sinon. Écrit à
/// chaque appel dans un tampon unique de 128 octets (UI-03 : plus de coupure à 47 octets ; le bandeau coupe aux espaces)
const char *text();

} // namespace od3d::op_status
