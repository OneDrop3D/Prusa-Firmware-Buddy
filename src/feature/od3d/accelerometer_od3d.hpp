/// @file
/// OneDrop3D (ACC-1) : règle commune des tests qui ont besoin de l'accéléromètre (F22 vitesses critiques M1993, F33
/// amortissement M1997).
///
/// Sur la CORE One, l'accéléromètre se clipse sur la buse et ne se branche que le temps d'une calibration :
/// - avant tout mouvement, le test vérifie qu'il répond (ready()) ; sinon il est refusé sans rien bouger, et son écran
///   demande de le fixer sur la buse et de le brancher, avec « Réessayer » / « Annuler » (ask_accelerometer_retry(),
///   gui/od3d/accelerometer_guide_od3d.hpp) ;
/// - aucune fonction ne suppose l'accéléromètre pendant une impression : les fonctions permanentes n'utilisent que des
///   valeurs enregistrées pendant une calibration (F33 : l'amortissement est écrit dans la configuration de l'input
///   shaper de Prusa).
#pragma once

#include <atomic>
#include <cstdint>

namespace od3d::accel {

/// Ce qu'on sait de l'accéléromètre à clipser sur la buse (et de la chaussette retirée avant lui) ; oublié au redémarrage.
/// Audit du 22/12 (n° 3) : un seul état pour toute l'imprimante, il n'était connu que de l'assistant. Écrit par l'interface
/// (accelerometer_asked(), accelerometer_removed()) et par les assistants de Prusa quand ils le font fixer (M1959, M1977), lu
/// aussi par le réseau et Marlin
enum class Mounted : uint8_t {
    unknown, ///< rien demandé ni confirmé depuis le démarrage : une coupure a pu arriver pendant ses tests
    asked, ///< un écran a demandé de retirer la chaussette ou de le fixer, qu'on l'ait fait ou non
    removed, ///< retrait confirmé
};
inline std::atomic<Mounted> mounted = Mounted::unknown;

/// Il est peut-être sur la buse : rien ne chauffe, ne prend l'origine ni n'imprime. Toujours faux s'il est dans la tête (CORE One L, INDX)
inline bool maybe_on_nozzle() { return mounted == Mounted::asked; }

/// L'interface pose la question dès qu'elle peut (accelerometer_step) : l'utilisateur quitte un écran ou un assistant qui l'a fait
/// fixer, ou une demande du réseau vient d'être refusée à cause de lui (le refus ne se voyait nulle part)
inline std::atomic<bool> question_due = false;
inline void ask_soon() { question_due = maybe_on_nozzle(); }

/// Avant une impression ou une installation demandée par le réseau ; vrai : la refuser
inline bool refuse_remote() {
    ask_soon();
    return maybe_on_nozzle();
}
inline constexpr const char *refusal = "Accelerometer still on the nozzle? Answer on the printer screen"; ///< pour l'appareil qui demande

/// Moyenne des échantillons, tête à l'arrêt (m/s²) : la pesanteur si la puce répond vraiment (entre 0,5 et 1,5 g).
/// Une puce débranchée après avoir été vue laisse le bus SPI en l'air : octets tous à 0 ou tous à 1, soit presque 0 g.
constexpr bool gravity_plausible(float mean_x, float mean_y, float mean_z) {
    constexpr float g = 9.80665f;
    const float norm2 = mean_x * mean_x + mean_y * mean_y + mean_z * mean_z;
    return norm2 >= (0.5f * g) * (0.5f * g) && norm2 <= (1.5f * g) * (1.5f * g);
}

/// Fil de Marlin, tête à l'arrêt, avant tout mouvement : l'accéléromètre est détecté (Prusa le recherche à chaque
/// session, il peut donc être branché après le démarrage), ses échantillons arrivent et montrent la pesanteur.
/// Dure moins de 0,3 s. INDX sans tête prise : vrai sans lire, l'accéléromètre est dans chaque tête (take_head).
bool ready();

/// Étalonnage de M958, tête immobile (15 s, 20 000 échantillons) : ce qu'il peut en manquer. Un seul le faisait échouer, alors
/// qu'il ne mesure qu'une durée ; jamais une erreur de liaison
constexpr bool loss_tolerated(uint32_t lost, bool link_error) {
    return !link_error && lost <= 40;
}

inline constexpr float sample_us = 1e6f / 1344.f; ///< un échantillon de la puce
/// Échantillons qui manquent entre deux lectures distantes de gap_us ; overrun : la puce dit en avoir écrasé au moins un
constexpr uint32_t missing_samples(uint32_t gap_us, bool overrun) {
    const uint32_t periods = uint32_t(float(gap_us) / sample_us + 0.5f);
    return periods > 1 ? periods - 1 : uint32_t(overrun);
}
/// Remplacés par le précédent pour garder le rythme : 3 de suite au plus, 2 % des échantillons depuis clear() (2 au début) ; au-delà,
/// la mesure échoue. Jamais pour une erreur de liaison (hw_good)
constexpr bool fill_allowed(uint32_t missing, uint32_t filled, uint32_t samples) {
    const uint32_t budget = samples / 50 > 2 ? samples / 50 : 2;
    return missing <= 3 && filled + missing <= budget;
}

/// Ce que les mesures ont vu depuis le dernier échec : LIS2DH12Poller le remplit, diagnose() l'écrit sur la clé et le remet à zéro
struct Stats {
    uint32_t samples = 0;
    uint32_t overruns = 0; ///< la puce a écrasé un échantillon : sondage en retard
    uint32_t queue_full = 0; ///< file pleine : Marlin ne lisait plus
    uint32_t restarts = 0; ///< transfert resté sans fin, relancé
    uint32_t filled = 0; ///< échantillons remplacés par le précédent
    uint32_t spi_errors = 0; ///< transfert refusé ou en erreur : la mesure échoue
    uint32_t timeouts = 0; ///< la puce n'a pas répondu en 5 ms au début ou à la fin d'une mesure
    uint32_t poll_gap_us = 0; ///< plus long écart entre deux sondages (330 normalement)
    uint32_t poll_gap_pc = 0; ///< où en était la tâche interrompue à la fin de cet écart : la fin d'une section critique trop longue
    uint32_t read_gap_us = 0; ///< plus long écart entre deux lectures de la file par Marlin
};

/// Pourquoi une mesure a échoué. « Pas de réponse » et « un échantillon perdu » se ressemblent : un fil en l'air lit 0xFF, comme un
/// échantillon écrasé. L'identité de la puce, relue link_reads fois, les départage
enum class Link : uint8_t {
    silent, ///< aucune bonne réponse : débranché, ou la carte est en court-circuit
    loose, ///< une partie seulement : faux contact
    good, ///< toutes : l'imprimante a manqué des échantillons, ou l'un était faux
};
inline constexpr uint16_t link_reads = 200;
constexpr Link link(uint16_t answers) {
    return answers == 0 ? Link::silent : answers < link_reads ? Link::loose
                                                              : Link::good;
}

/// Fil de Marlin, aucune mesure en cours : relit l'identité de la puce, 100 fois à la suite (quelques ms) puis 100 fois en 0,3 s.
/// Puis une ligne dans /usb/OD3D_ACCEL.TXT (Stats). from : le G-code qui a échoué
/// INDX : rien, l'accéléromètre de la tête est lu par MODBUS
void diagnose(const char *from);
inline std::atomic<uint16_t> answers = 0; ///< bonnes réponses au dernier diagnose(), sur link_reads

/// Trois mesures de suite ont échoué (measure_repeat, M958) : il a cessé de répondre en route (câble, pose). Vrai : la série de
/// l'assistant tourne ; elle s'arrête là et le dit elle-même (calib_assistant::lost_tests), sans l'avertissement de Prusa
bool note_lost();

/// INDX (revue du 26/11) : l'accéléromètre est celui de la tête active, lu par MODBUS ; sans tête, il ne répond pas.
/// Après l'origine et la levée de Z, une mesure prend une tête comme l'input shaper de Prusa (M1959) ; ailleurs, rien.
/// false : la prise a échoué (la mesure s'arrête), sans l'écran rouge de mapi::ensure_tool_with_accelerometer_picked
[[nodiscard]] bool take_head();

/// Va en (x, y) à la hauteur actuelle. INDX (IC-1) : par le chemin du parcage de Prusa (sortie des docks en Y, puis
/// autour du nettoyeur), jamais en diagonale depuis le bac ou un dock ; ailleurs en ligne droite à speed (mm/s,
/// accéléromètre clipsé : la vitesse de l'assistant de Prusa). false : arrêt demandé ou pas d'origine
bool move_to(float x, float y, float speed);

/// Hauteur des mesures au centre du plateau : mi-course, jamais plus bas que maintenant ni qu'une pièce restée sur le plateau
/// (audit du 25/12, B3 : l'assistant y descendait la buse)
float measure_height();

/// Une tête peut mesurer : INDX, une tête prise ou un dock calibré (sinon rien à prendre : refus « calibrez d'abord les
/// docks », avant tout mouvement) ; ailleurs, toujours
bool head_available();

/// La buse qui portera l'accéléromètre dépasse max_c (mesure ou consigne) : INDX, la tête prise (une tête posée lit
/// -1 °C) ; sans tête, toutes (celle que la mesure prendra garde sa consigne au dock et chaufferait une fois prise)
bool nozzle_hot(float max_c);

} // namespace od3d::accel
