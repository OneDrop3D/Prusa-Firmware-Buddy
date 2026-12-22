/// @file
/// OneDrop3D : mode stylo (traceur), côté Marlin. Contrat des fichiers : doc/od3d/STYLO.md ; cotes et calculs :
/// stylo_math_od3d.hpp ; écran : gui/od3d/screen_stylo_od3d.hpp. CORE One seulement (HAS_OD3D_STYLO) : ailleurs, M2020
/// refuse le fichier (M2020_od3d.cpp) et les crochets ci-dessous ne font rien.
///
/// Déroulé (fil de Marlin, rien d'imbriqué : pile de Marlin de 5 440 o) :
/// - M2020 : contrôles, chauffes coupées, « Retirez le stylo » (E1), refroidissement (E2), « Videz le plateau » (E3),
///   puis origine et mesure du plateau mises en file d'injection (E4), et la main est rendue ; M2020 S2, en file après
///   elles : maillage décalé du vecteur stylo − buse, nivellement actif, limites posées, « Posez la base » (E5) ;
/// - M2021 : échange du stylo (E10, E6), calage X/Y (E7, E7b), calage Z (E8), décalages et butées du dessin ;
/// - M2022 : échange, tout est remis comme avant, « Retirez le stylo » (E11).
/// L'écran envoie des demandes (boutons, pas des déplacements) ; les attentes des codes M les lisent et font les
/// déplacements elles-mêmes (la file des G-codes est bloquée pendant un code M).
///
/// Sûreté : aucune chauffe (consignes remises à 0, les températures sont seulement lues) ; tant qu'un stylo est monté,
/// toute origine est refusée et une coupure de courant n'est jamais reprise.
#pragma once

#include <option/has_od3d_stylo.h>

#include <atomic>
#include <cstdint>

namespace od3d::stylo_math {
struct Entree;
}

namespace od3d::stylo {

/// Étape du guide montrée par l'écran (plan du 10/12, §2)
enum class Etape : uint8_t {
    aucune,
    retirer, ///< E1 : retirez le stylo, origine à venir
    refroidir, ///< E2
    vider, ///< E3 : videz le plateau
    mesure, ///< E4 : origine et mesure du plateau en cours
    base, ///< E5 : posez la base et la feuille
    monter, ///< E6 : stylo i sur n
    calage_xy, ///< E7 : pointe au centre du rond
    garder_xy, ///< E7b
    calage_z, ///< E8 : pointe sur la plaque
    retirer_n, ///< E10 : retirez le stylo précédent
    fin, ///< E11 ; valeurs[0] : un stylo est monté (sinon, seule sa vis est à retirer)
    monte, ///< E12 : un stylo est peut-être encore monté
    refus_haut, ///< R5, puis arrêt
    refus_atteinte, ///< R5 (bas ou côtés), puis arrêt
    refus_rond, ///< R6, retour à E7
    refus_court, ///< R7, retour à E6
    refus_degagement, ///< R8, retour à E6
    refus_long, ///< R9, retour à E6
    auto_z, ///< calage Z par le capteur de force, dans la poche (F1b)
    auto_xy, ///< calage X/Y par le capteur, sur le rond
    refus_capteur, ///< le capteur ne sent pas le stylo : calage à la main
    refus_refaire, ///< rond mal mesuré : calage à refaire, une fois
    porte_ouvrir, ///< avant la première origine : porte ouverte (capteur absent : l'utilisateur le confirme) (F1c)
    porte_fermee, ///< porte fermée pendant le travail : rien ne bouge
    porte_stylo, ///< hors mode stylo : origine ou impression refusée, porte-stylo monté et porte fermée
    garder_porte_stylo, ///< fin : le porte-stylo reste-t-il monté ?
    detecte, ///< stylo détecté par son poids (valeurs[0] : g), seulement montré (STY-01)
    doigt, ///< test du doigt (STY-01), une seule fois : pousser la pointe, force en direct ; ou à la main
    refus_pression, ///< calage par le capteur : pression visée pas atteinte 2 mm sous le contact, calage à la main
    trop_fort, ///< §5 : la limite (valeurs[0] : g) depuis le zéro en l'air, la pointe a été relevée ; valeurs[1] : la suite est à la main
    trop_agite, ///< §5 bis : bruit de la cellule trop fort (valeurs : bruit, pression visée [g]), à la main
    cellule_ecartee, ///< R4 : cellule muette au zéro (valeurs : 1 peu d'échantillons, 2 figée ; n ; ms), à la main
    refus_course, ///< §5 : rien senti 3 mm sous le contact attendu (le stylo a bougé ?), calage à la main
    gravite, ///< A1 : buse au-dessus de la poche, bague vide : le stylo glisse jusqu'à la tôle, on serre la vis
    vider_bague, ///< avant le calage par gravité : un stylo est encore dans la bague, le retirer
    essai_vide, ///< avant l'essai à blanc (STY-04) : « La bague est vide » ou retour
    meme_base, ///< dessins enchaînés : même base (pas de mesure du plateau ; valeurs[0] : ni d'origine), ou base déplacée
    arret_porte, ///< STY-03 : porte fermée pendant un mouvement, tracé arrêté net ; retirer le stylo
    arret_choc, ///< STY-06 : choc détecté par Prusa en mode stylo, tracé arrêté ; retirer le stylo
    decompte, ///< T175 : porte ouverte, « Départ dans N s » (valeurs[0]) avec « Annuler »
    retenu, ///< T175 : départ annulé pendant le décompte, rien ne part avant « Continuer » (mode stylo)
    auto_feuille, ///< T176 : calage de la hauteur par le capteur, sur la feuille (au premier point du premier trait)
    refus_impression, ///< STY-10, B1 : impression 3D refusée, porte-stylo monté et « Impressions 3D avec le porte-stylo » à Non
    retirer_vis, ///< T179 : impression 3D, avant l'origine : « Retirez la vis du stylo. », « C'est fait » (10 min au plus)
    arret_vis, ///< T179 : impression 3D arrêtée, la vis n'a pas été retirée en 10 min (hors impression)
    refus_feuille, ///< A6 : calage sur la feuille refusé (valeurs[0] : mm plus haute que prévu ; 0 : rien senti), retour à E6
    placer_rond, ///< T182c : rond introuvable par le capteur ; la pointe au-dessus du rond avec la croix, puis la recherche repart
    trajet, ///< audit du 22/12, n° 47 : la tête va d'une étape à l'autre ; aucun bouton de l'étape finie
    arret_capteur, ///< audit du 22/12, n° 50 : la cellule s'est tue pendant un mouvement surveillé, tracé arrêté ; retirer le stylo
};

/// Calage du dépassement : par le capteur de force, à la main, par gravité. T170 (bêta .50 : « il faut que ce soit
/// activé de base ») : chaque travail (M2020) part du capteur ; le bouton « Calage : … » ne change que le travail en
/// cours, rien n'est gardé
enum class Mode : uint8_t {
    capteur,
    main,
    gravite,
    count,
};

/// Couleur d'un stylo que le fichier ne donne pas (M2021 sans C, ou C mal écrit)
inline constexpr uint32_t sans_couleur = UINT32_MAX;

/// Ce que l'écran montre (lu depuis l'interface)
struct Vue {
    Etape etape;
    uint8_t stylo; ///< numéro du stylo en cours (1 à n)
    uint8_t stylos;
    bool blanc; ///< essai à blanc
    int16_t valeurs[4]; ///< E2 : buse, seuil, plateau, seuil [°C] ; R5 : mm ; R8 : dépassement, requis [mm]
    int16_t force; ///< sur la pointe [g], vers le haut positive, pendant les calages (tare : pointe en l'air)
    uint32_t couleur; ///< du stylo en cours (M2021 C), 0xRRGGBB ; sans_couleur : pas donnée
    bool bouge; ///< un pas à la main en cours (les boutons du plateau attendent)
    uint8_t bouts; ///< touches au bout de leur course, un bit chacune, dans l'ordre de la page : Y+, X-, X+, Y-, plateau qui monte, qui descend
};

/// Demande de l'écran
enum class Demande : uint8_t {
    aucune,
    valider, ///< bouton principal
    second, ///< second bouton
    pas_x, ///< pas en X, Y ou Z (centièmes de mm, signé)
    pas_y,
    pas_z,
};

#if HAS_OD3D_STYLO()

Vue vue();
/// Nom du stylo en cours (M2021 N)
const char *nom();
/// montree : l'étape que l'écran montrait quand le bouton a été pressé (une demande faite pour une autre est ignorée)
void demander(Etape montree, Demande d, int16_t centiemes = 0);
/// A2 : l'écran montre le décompte (Etape::decompte), dessiné, sans dialogue par-dessus, écran allumé ; appelé à chaque
/// tour de l'interface tant que c'est vrai. Marlin ne compte les 3 s que pendant ce temps
void decompte_vu();
/// STYLO-3 : « Arrêter » confirmé à l'écran du guide, après marlin_client::print_abort() : celui-ci ne prend pas pendant une
/// mise en pause demandée à distance ; Marlin le refait à chaque tour, après un arrêt net, jusqu'à ce qu'il prenne
void arreter();

/// Contenu de M2020 contrôlé (M2020_od3d.cpp) : chauffes coupées, guide jusqu'à la mesure du plateau
void m2020(const stylo_math::Entree &e);
/// M2020 S2 (interne) : suite après l'origine et la mesure du plateau
void m2020_suite();
/// M2020 S4 (interne, R-b) : impression 3D, porte-stylo et vis montés : « Retirez la vis du stylo. » avant tout le G-code
/// de départ (il chauffe avant son origine) ; injecté par on_print_start()
void m2020_vis();
/// M2020 S3 (interne) : met en file le point suivant de la mesure du plateau, ou le remplissage et M2020 S2
void m2020_point();
/// q : pression visée de ce stylo [g] (M2021 Q), < 0 : le réglage ; x, y : point de calage de la hauteur sur la feuille
/// (M2021 X Y, mm de la feuille, T176), NaN : absent (calage dans la poche)
void m2021(uint8_t stylo, uint8_t stylos, const char *nom, uint32_t couleur, int32_t q, float x, float y);
/// limites (M2022 H1, T187f) : le travail a poussé les limites ; la feuille suivante refait l'origine X/Y
void m2022(bool limites);

/// Total réglé pour le stylo en cours [mm], positif : plus d'appui
float appui_total();
/// Réglage fin de l'appui pendant le tracé, depuis l'interface (feuille « Appui » de l'écran Impression) : le total voulu,
/// au pas de stylo_math::appui_pas, borné à ± stylo_math::appui_max ; step() bouge l'axe. Remis à 0 à chaque stylo (M2021)
void appui_vers(float total);
/// Pression visée du stylo en cours [g] ; regler_pression(±1) la change de stylo_math::pression_pas_g, et le réglage
/// avec (interface, « Stylo i sur n »)
uint8_t pression();
void regler_pression(int8_t sens);
/// T170 : calage du travail en cours (le capteur au départ de chaque M2020) ; changer_mode() passe au suivant, pour ce
/// travail seulement (interface, « Stylo i sur n »)
Mode mode();
void changer_mode();
/// Le fichier trace avec le stylo en cours (ses décalages posés, guide fini), jusqu'au prochain M2021 ou à la fin ; lu
/// par l'interface
bool trace();
/// 19/12 : Réglages › Impression › « Porte-stylo monté » (interface) ; pris par step() hors impression et hors mode stylo
void declarer_porte_stylo(bool monte);

// ---- Crochets dans le code de Prusa ----

/// marlin_server, boucle : consignes de chauffe remises à 0 en mode stylo, moteurs tenus, E12
void step();
/// PrintInit : fichier stylo (M862.6 P"OD3D Stylo") ou non
void on_print_start(bool fichier_stylo);
/// finalize_print : tout est remis comme avant
void on_print_end();
/// L'impression en cours est un fichier stylo (de PrintInit à la fin) : ni rétraction automatique, ni sécurité collision ;
/// lu aussi par l'interface (atomique)
bool fichier();
/// G28_no_parser : true si un stylo est peut-être monté, ou mode stylo ou vis du stylo montée et porte fermée hors d'un
/// G-code de l'impression (l'impression en cours est arrêtée). Travail au stylo, dans un G-code, porte fermée : attend la
/// porte et le décompte (T171), puis false. Impression 3D, porte-stylo et vis montés : « Retirez la vis du stylo. » d'abord
/// (T179) ; vis retirée, aucune règle de porte
bool refuse_origine();
/// print_resume : true tant que la porte est fermée, en mode stylo ou vis du stylo montée (T179)
bool refuse_reprise();
/// STYLO-6 : la même règle pour l'interface (atomiques et capteur brut : le filtre de la porte est au fil de Marlin)
bool reprise_attend_porte();
/// apply_motion_limits, avant toute butée logicielle (T172) ; y : le but du mouvement, en Y natif. Porte rouverte : la
/// butée avant tombe avant ce mouvement. Porte fermée pendant le tracé : un mouvement qui irait dans la zone avant attend
/// la porte (« Rouvrez la porte », jamais rogné par la butée), puis repart seul ; déjà parti dans la zone : arrêt net
void avant_butees(float y);
/// G29, G30 (relecture D-B) : true si un stylo est peut-être monté (le palpage de Prusa ne verrait pas la pointe : sa
/// force est de l'autre signe) ; l'impression en cours est arrêtée
bool refuse_palpage();
/// M290 : true en mode stylo (l'appui passe par « Appui », borné et défait à chaque stylo)
bool refuse_babystep();
/// CrashRecovery_Begin : true en mode stylo (STY-06) : pas de reprise après choc (elle referait l'origine), l'impression
/// s'arrête
bool arret_sur_choc();
/// T177 : printer_state::get_state (Prusa Connect, PrusaLink) : vrai pendant nos attentes d'un geste de l'utilisateur, au
/// cours d'une impression (changer de stylo, ouvrir ou rouvrir la porte, calage à la main, retirer le stylo et sa vis,
/// retirer la vis avant une impression 3D, « Reprendre ? », un refus à lire…) : Connect reçoit DeviceState::Attention
/// et prévient le téléphone. Aucun bouton à distance (pause et reprise y sont refusées) ; « Arrêter » reste permis. Lit
/// un atomique : depuis n'importe quelle tâche
bool attend_utilisateur();
/// Coupure de courant (ac_fault_isr) : vrai dès M2020 et tant qu'un stylo est monté ; lit un std::atomic<bool>
extern std::atomic<bool> sans_reprise_;
inline bool sans_reprise() {
    return sans_reprise_.load(std::memory_order_relaxed);
}
/// T180 : G29 (ubl_G29.cpp), avant de forcer le ventilateur du heatbreak : true en mode stylo, buse froide et ventilateur
/// voulu éteint par la régulation (pwm_voulu, Fans::heat_break().get_pwm()) : G29 l'éteint au lieu de le mettre à fond
bool ventilateur_eteint_g29(uint8_t pwm_voulu);
/// park_head : pointe remontée à la hauteur de survol si elle est plus bas
void avant_parcage();
/// unpark_head_XY : dégagement au-dessus du point de reprise (Prusa : 5 mm), la hauteur de survol en mode stylo
float degagement_reprise(float prusa);

#else

inline bool fichier() { return false; }
inline bool attend_utilisateur() { return false; }
inline bool refuse_origine() { return false; }
inline bool refuse_reprise() { return false; }
inline bool reprise_attend_porte() { return false; }
inline void avant_butees(float) {}
inline bool arret_sur_choc() { return false; }
inline bool refuse_palpage() { return false; }
inline bool refuse_babystep() { return false; }
inline bool sans_reprise() { return false; }
inline void step() {}
inline void on_print_start(bool) {}
inline void on_print_end() {}
inline void avant_parcage() {}
inline bool ventilateur_eteint_g29(uint8_t) { return false; }
inline float degagement_reprise(float prusa) { return prusa; }

#endif

} // namespace od3d::stylo
