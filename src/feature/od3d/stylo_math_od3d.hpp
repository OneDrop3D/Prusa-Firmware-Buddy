/// @file
/// OneDrop3D : mode stylo (doc/od3d/STYLO.md), calculs purs, sans Marlin (tests/unit/feature/od3d/stylo_math_test.cpp).
/// Toutes les cotes du mode stylo sont ici, et nulle part ailleurs : base posée sur le plateau (cadre de la feuille A5,
/// rond de calage X/Y, poche de calage Z), porte-stylo fixé à la tête, limites de la machine.
///
/// Repères :
/// - « fichier » : celui du G-code de PrintForge, origine au coin bas gauche de la feuille, X à droite, Y vers le fond,
///   Z = 100 + hauteur de la pointe au-dessus de la feuille ;
/// - « rond » : origine au centre du rond de la base, mêmes axes, hauteurs au-dessus de la tôle ;
/// - « natif » : position de la buse en machine (current_position de Marlin).
/// Le décalage stylo − buse n'est jamais mesuré : quand la buse est en B (calage X/Y validé), la pointe est au centre du
/// rond ; un point (x ; y) de la feuille est donc sous la pointe quand la buse est en B + coin_feuille + (x ; y).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace od3d::stylo_math {

struct Point {
    float x, y;
};

/// Rectangle x0 ≤ x1, y0 ≤ y1
struct Rect {
    float x0, y0, x1, y1;
};

// ---- Cotes (base et porte-stylo remesurés le 11/12 au soir, doc/od3d/STYLO.md §1.7) ----

inline constexpr float feuille_l = 148.f; ///< A5, toujours en portrait
inline constexpr float feuille_h = 210.f;
/// Coin bas gauche de la feuille, repère du rond : l'ouverture du cadre fait 148,0 (la feuille y tient juste), le
/// haut de la feuille contre la barre du haut à +85
inline constexpr Point coin_feuille { 20.5f, -125.f };
/// Bande de chaque côté de la feuille où le dessin ne va pas (R4, STY-11) : les barres du cadre (5 mm de haut) touchent
/// la feuille de Y 60 à 210, et le corps du stylo (rayon 4 à 10 mm) les frotterait
inline constexpr float marge_cote = 5.f;
inline constexpr Point point_calage_z { 1.f, 30.f }; ///< pointe dans la poche (tôle nue), repère du rond : le premier point (T183)
inline constexpr Point rond_nominal { 31.9f, 127.f }; ///< centre du rond en machine (± 2 mm), base sur les pions
/// Pointe − buse, stylo plaqué au fond de la bague par la vis : la seule cote du porte-stylo (STY-07). Mesure du 11/12 au
/// soir (pièce d'alors, recalée sur tête.step par ses deux trous M3 et les faces de la plaque de Prusa) : axe de la bague à
/// (+13,8 ; −39,75) de la buse (± 0,4, le jeu des trous) ; un stylo de Ø d a son axe à −39,9 + (10 − d/2) en Y : milieu
/// −36,9. T182 (13/12, nouvelle pièce « version réduite bêta », « outils tete/beta retrecissement retrecit /plaque coté
/// E1.stl », 17 h 24 et 18 h 55, même bague) : même repère que « outils tete/plaque coté E1.stl » (12/12) ; alésage Ø 20
/// (cercle des coupes, écart 0,001 mm) en (23,590 ; 23,490) → (25,240 ; 16,489) ; trous M3 inchangés à 0,001 mm près,
/// plaque inchangée (X 0 → 4,5) ; vis M10 toujours devant la bague. Recalés sur les deux trous de la plaque de Prusa
/// (25 mm d'écart, Y 42,85 de la buse), l'ancienne pièce redonne l'axe à Y −39,75 (la cote d'avant), la nouvelle à
/// (+12,12 ; −32,75) : l'écart (−1,65 ; +7,00) en machine (X et Y retournés par le recalage), ajouté à l'ancien nominal
inline constexpr Point decalage_nominal { 12.15f, -29.9f };
/// Buse quand la pointe est au centre du rond, en nominal : (19,75 ; 156,9) (T182 ; (18,1 ; 163,9) avec l'ancienne pièce)
inline constexpr Point buse_au_rond_nominale { rond_nominal.x - decalage_nominal.x, rond_nominal.y - decalage_nominal.y };
inline constexpr Point echange { 205.f, 40.f }; ///< buse à l'échange des stylos
inline constexpr float z_echange = 120.f; ///< plateau à l'échange, et tant que le dépassement est inconnu
inline constexpr float survol = 14.f; ///< pointe au-dessus de la feuille pendant nos trajets (rond 11 + 3)
/// Levée la plus haute qu'un fichier peut demander entre deux traits (PrintForge : 1 à 10 mm) : le premier G0 du fichier,
/// sans Z, part de la hauteur où M2021 laisse la pointe, toujours au moins aussi haut
inline constexpr float levee_max = 10.f;
inline constexpr float papier = 0.10f;
/// R5 (relecture du 13/12) : pendant « Rouvrez la porte » au milieu du tracé (T172), la pointe se lève de tant (la levée
/// par défaut de PrintForge, Z102 du contrat), puis se repose au même endroit avant de repartir : un feutre posé sur le
/// papier y ferait une tache. Le fichier ne donne pas sa levée au firmware
inline constexpr float levee_attente = 2.f;
inline constexpr float buse_max_c = 50.f; ///< départ refusé au-dessus (attente E2)
inline constexpr float plateau_max_c = 40.f;
/// T180 (bêta .51 : « le ventilateur de la tête, celui de devant, se met à fond » pendant la mesure du plateau du mode
/// stylo) : G29 (ubl_G29.cpp) force le ventilateur du heatbreak à fond, sans PWM (le PWM bruite la cellule), et ne l'éteint
/// jamais (du filament coulerait dans une buse chaude). En mode stylo, la buse est froide et toute chauffe coupée : on
/// l'éteint (sans PWM non plus), mais seulement si la régulation de Prusa le veut éteint (pwm_voulu = 0, le heatbreak est
/// froid) et la buse sous le seuil où Prusa ne l'éteint jamais (HEATBREAK_FAN_ALWAYS_ON_NOZZLE_TEMPERATURE, vérifié dans
/// stylo_od3d.cpp) : pendant G29, il fait ce qu'il ferait hors de G29, aucune protection n'est affaiblie
inline constexpr float buse_ventilateur_c = 45.f;
constexpr bool ventilateur_eteint_g29(bool mode_stylo, uint8_t pwm_voulu, float buse_c) {
    return mode_stylo && pwm_voulu == 0 && buse_c < buse_ventilateur_c; // température NaN : faux, à fond
}
inline constexpr float depassement_min = 7.f; ///< pointe sous la buse ; moins : la buse toucherait un mur de la poche
inline constexpr float depassement_max = 60.f;
/// Essai à blanc (STY-04) : la buse au-dessus de la feuille comme si un stylo dépassait de 65 mm, plus que le plus long
/// admis : un stylo oublié dans la bague ne touche ni la feuille ni le rond
inline constexpr float depassement_essai = depassement_max + 5.f;
inline constexpr float e7_au_dessus = 31.f; ///< E7 : pointe 20 mm au-dessus du rond (11) pour le plus long stylo admis
/// Calage par gravité (A1, réglage par défaut) : la buse au-dessus de la poche à cette hauteur, bague vide ; le stylo glisse
/// dans la bague jusqu'à la tôle et l'utilisateur serre la vis : le dépassement vaut cette hauteur, sans descente au moteur
/// avec un stylo. 20 mm : dans la consigne de 15 à 25, la buse 15 mm au-dessus des murs de la poche
inline constexpr float z_gravite = 20.f;
inline constexpr float e8_buse_z_min = depassement_min; ///< E8 : plus bas, c'est R7

// ---- Calage à la main : le pas choisi, en un mouvement surveillé (mouvement continu, plus bas) ----

inline constexpr float consigne_max = 25.f; ///< « Pointe 15 à 25 mm sous la buse »
/// E7, dépassement connu : la pointe part 2 mm au-dessus du plus haut dessus possible du rond, et jamais plus bas que lui
inline constexpr float e7_au_dessus_du_rond = 2.f;
inline constexpr float plausible_mm = 12.f; ///< R6 : écart admis à la position nominale, en X et en Y
/// R5 (relecture du lot 52) : un centre confirmé par l'utilisateur (T182c : il a montré le rond ; E7 : il a centré la
/// pointe) est admis jusqu'à 25 mm du nominal : une future pièce, sans nouveau firmware ; un centre trouvé par le capteur
/// seul reste à plausible_mm. Les croix de ces deux étapes vont jusque-là (avant : 15 mm), et le dernier centre gardé
/// sert de départ s'il est dans cette marge
inline constexpr float plausible_aide_mm = 25.f;
/// Où la buse peut aller pendant le tracé. Buse jamais sous Y 28 : C3 (relecture du lot 52), Y 35 venait de l'ancien
/// porte-stylo, avancé de 39 mm vers la porte ; la bague et la vis de la nouvelle pièce ont reculé de 7 mm (T182a), 28
/// garde le même jeu (porte ouverte, l'origine va déjà à Y −19)
inline constexpr Rect atteinte_buse { -2.f, 28.f, 252.f, 221.f };
inline constexpr float z_contact = 100.f; ///< Z du fichier : pointe sur la feuille
inline constexpr float z_fichier_min = 99.4f; ///< appui de 0,6 mm au plus (butée logicielle)
/// mm/s, nos trajets en X/Y (échange, calages, pose du dessin). T187 (15/12 : « en terme de vitesse de traçage enlève les
/// limites ») : plus un plafond du tracé ; M2020 remet M203 et M201 X Y aux valeurs d'office de Prusa (T187d), bornées
/// par la machine
inline constexpr float vitesse_xy = 150.f;
inline constexpr float vitesse_z = 20.f; ///< mm/s, plafond de Z pendant le mode, et nos mouvements en Z
inline constexpr float acceleration = 1500.f; ///< mm/s²
inline constexpr float appui_max = 0.2f; ///< réglage fin de l'appui (phase 2) ; les babysteps passent sous la butée du dessin
inline constexpr float appui_pas = 0.02f;

/// Demande de l'écran (relecture R1) : l'étape que l'écran montrait quand le bouton a été pressé voyage avec elle ; une
/// demande faite pour une autre étape est ignorée (une tape « À la main » n'est jamais lue comme la réponse à l'écran
/// suivant)
constexpr uint32_t paquet_demande(uint8_t etape, uint8_t demande, int16_t centiemes) {
    return uint32_t(etape) << 24 | uint32_t(demande) << 16 | uint16_t(centiemes);
}
struct DemandeLue {
    uint8_t demande; ///< 0 : aucune
    int16_t centiemes;
};
constexpr DemandeLue lire_demande(uint32_t paquet, uint8_t etape_montree) {
    if (uint8_t(paquet >> 24) != etape_montree) {
        return { 0, 0 };
    }
    return { uint8_t(paquet >> 16), int16_t(paquet & 0xffff) };
}
inline constexpr uint8_t stylos_max = 8;
inline constexpr uint8_t version = 1; ///< V du contrat

/// Origine et mesure du plateau sans stylo, mises en file par M2020 : origine, maillage vidé, puis un point à la fois
/// (M2020 S3, interne : il met en file le point suivant, puis le remplissage G29 P3.13 et M2020 S2)
inline constexpr const char *gcode_mesure = "G28\nG29 I-1\nM2020 S3";
inline constexpr const char *gcode_remplir = "G29 P3.13\nM2020 S2";
/// Raccourci « plusieurs feuilles », X/Y perdus : origine X/Y seule, plateau déjà baissé
inline constexpr const char *gcode_origine_xy = "G28 X Y\nM2020 S2";

// ---- Mesure du plateau : là où la pointe va, en grille grossière (11/12, demande de l'utilisateur) ----

/// Le palpage de Prusa ne touche que des points majeurs de son maillage (7 × 7, tous les 36,9 mm en X et 32,1 en Y sur
/// la CORE One) ; on en prend quelques-uns, palpés un par un, le reste est rempli par Prusa (G29 P3.13)
inline constexpr uint8_t majeurs_n = 7;
inline constexpr float maillage_marge = 3.f; ///< autour de la zone de la pointe : pose de la base (± 2) + 1
/// Écart maximal entre deux points palpés voisins sur un axe : un dessin de 60 mm (66 avec la marge) est toujours encadré
/// par 2 points (66 + 2 × 36,9 < 140) ; la feuille entière par 3 × 3
inline constexpr float maillage_ecart_max = 140.f;

/// Zone de la tôle sous la pointe pendant le tracé de la boîte (repère de la feuille), rond nominal, ± maillage_marge
Rect zone_pointe(const Rect &boite);
/// Zone à mesurer (relecture D-E) : zone_pointe() et la poche du calage Z, tous ses points (T183), ± maillage_marge + la
/// tolérance du calage
Rect zone_mesure(const Rect &boite);

/// Points palpés sur un axe : indices k (0 à 6) des points majeurs m (croissants) ; celui juste en dessous de a et celui
/// juste au-dessus de b (le premier ou le dernier s'il n'y en a pas), et entre eux le moins de points pour qu'aucun écart
/// ne dépasse maillage_ecart_max
struct Axe {
    uint8_t n;
    std::array<uint8_t, majeurs_n> k;
};
Axe choisir(const std::array<float, majeurs_n> &m, float a, float b);

/// in est dans ext (bords compris)
constexpr bool contient(const Rect &ext, const Rect &in) {
    return in.x0 >= ext.x0 && in.y0 >= ext.y0 && in.x1 <= ext.x1 && in.y1 <= ext.y1;
}

/// Obstacle de la base : rectangle (repère du rond) et hauteur au-dessus de la tôle. Base du 11/12 au soir (« Base
/// plateau.stl » 19 h 20, SHA-256 9fb7186590c198b7…) : plus de patte arrière ni de vis (elle ne tient que par les deux
/// pions du fond), barres de côté de 150 mm
struct Obstacle {
    Rect r;
    float h;
};
inline constexpr std::array<Obstacle, 6> obstacles { {
    { { -5.f, -5.f, 5.f, 5.f }, 11.f }, // rond Ø 10
    { { -5.f, -5.f, 15.f, 10.f }, 5.f }, // socle du rond
    { { -15.f, 10.f, 15.f, 70.f }, 5.f }, // poche du calage Z (murs de 2 mm, intérieur compté aussi)
    { { 15.f, -65.f, 20.5f, 95.f }, 5.f }, // barre gauche
    { { 15.f, 85.f, 174.f, 96.f }, 5.f }, // barre du haut, bossages des trous des pions compris
    { { 168.5f, -65.f, 174.f, 95.f }, 5.f }, // barre droite
} };
/// Décalage réel − nominal, au plus, avant le calage X/Y : stylo de Ø 8 à 20 (± 3 en Y), recalage et bague (± 1,5)
inline constexpr Point tolerance { 1.5f, 5.f };
/// Après le calage X/Y, le décalage se lit (rond_nominal − buse au rond) : il ne reste que la pose de la base (± 2)
inline constexpr Point tolerance_calee { 2.f, 2.f };
/// T183 (bêta .51 : « avec un feutre ça use rapidement la feuille, donc la déplacer souvent ») : le toucher de la hauteur
/// dans la poche change de place à chaque calage, sur poche_points points. Intérieur de la poche (« Base plateau.stl »,
/// 9fb71865…, coupe à Z 0,5 : 28 × 56 mm, ouverte sur la tôle), repère du rond
inline constexpr Rect poche { -13.f, 12.f, 15.f, 68.f };
/// Pointe à au moins tant des murs : le corps du plus gros stylo (Ø 20) plus l'incertitude avant le calage X/Y (tolerance)
/// et la pose de la base (± 2). En X il ne reste que ± 0,5 mm autour du milieu (+1) : X ne bouge pas. En Y, de +29 à +51
inline constexpr Point poche_marge { 10.f + tolerance.x + 2.f, 10.f + tolerance.y + 2.f };
/// Un point tous les 5 mm (une pointe de feutre marque 1 à 3 mm), de +30 (le point d'avant) à +50
inline constexpr uint8_t poche_points = 5;
inline constexpr float poche_pas = 5.f;
constexpr Point point_poche(uint8_t i) {
    return { point_calage_z.x, point_calage_z.y + poche_pas * float(i % poche_points) };
}
inline constexpr Rect buse { -4.f, -4.f, 4.f, 4.f }; ///< autour de la pointe de la buse
inline constexpr Rect carenage { -21.4f, -14.8f, 26.9f, 31.2f }; ///< ventilateur, par rapport à la buse
inline constexpr float carenage_haut = 2.78f; ///< au-dessus de la pointe de la buse
inline constexpr float garde = 2.f; ///< jamais moins de 2 mm entre la tête et un obstacle

// ---- Calculs ----

/// Paramètres de M2020 tels que lus (NaN : absent)
struct Brut {
    float v, w, h, x, y, i, j, p;
};

/// Ce que décrit M2020 : boîte du dessin (repère du fichier) et nombre de stylos
struct Entree {
    Rect boite;
    uint8_t stylos;
};

enum class Lecture : uint8_t {
    ok,
    version, ///< R2 : V plus récent
    non_reconnu, ///< R3 : feuille, nombre de stylos, paramètre absent ou faux
    hors_feuille, ///< R4
};

/// Contrôle de M2020 (R2, R3, R4)
Lecture lire(const Brut &b, Entree &out);

/// Décalage logique − natif à poser pour que le fichier soit en mm de la feuille : (0 ; 0 ; 100) du fichier = pointe au
/// coin bas gauche, sur le papier. buse_au_rond : buse du calage X/Y ; depassement : Z natif de la buse au contact de la
/// tôle (calage Z, nivellement décalé actif)
struct Decalages {
    float x, y, z;
};
Decalages decalages(Point buse_au_rond, float depassement);

/// Boîte du dessin en coordonnées natives de la buse
Rect butees(const Entree &e, const Decalages &d);

/// Z natif de la buse pour un Z du fichier
inline constexpr float z_natif(const Decalages &d, float z_fichier) {
    return z_fichier - d.z;
}

/// Où M2021 laisse la buse (natif) : au-dessus du coin (xmin ; ymin) de la boîte, la pointe à survol de la feuille. Le
/// premier G0 du fichier (sans Z) part de là
inline constexpr float z_pose(const Decalages &d) {
    return z_natif(d, z_contact + survol);
}

/// Hauteur de la pointe au-dessus de la feuille pour une buse en z natif
inline constexpr float pointe_au_dessus(const Decalages &d, float z) {
    return z + d.z - z_contact;
}

/// R5 : mm de la boîte que la buse n'atteint pas (arrondis au mm supérieur) ; haut : au-delà du fond (Y), ailleurs : sur
/// les autres côtés
struct Atteinte {
    uint16_t haut = 0;
    uint16_t ailleurs = 0;
    bool ok() const { return haut == 0 && ailleurs == 0; }
};
Atteinte atteignable(const Rect &butees_buse);

/// R6 : la buse du calage X/Y est-elle là où le rond doit être, à marge près (plausible_mm ; plausible_aide_mm pour un
/// centre confirmé par l'utilisateur, R5)
bool plausible(Point buse_au_rond, float marge = plausible_mm);

/// Dépassement minimal pour que ni la buse ni le carénage n'approchent à moins de 2 mm un obstacle de la base pendant le
/// tracé de la boîte (repère du fichier), avec le décalage pointe − buse et sa tolérance ; jamais moins que
/// depassement_min. Avant le calage X/Y : le nominal et sa tolérance ; après : decalage_cale() et tolerance_calee
float degagement_requis(const Rect &boite, Point decalage = decalage_nominal, Point tol = tolerance);

/// Décalage pointe − buse lu au calage X/Y : la pointe est au centre du rond quand la buse est en buse_au_rond
constexpr Point decalage_cale(Point buse_au_rond) {
    return { rond_nominal.x - buse_au_rond.x, rond_nominal.y - buse_au_rond.y };
}

/// Hauteur de la buse au début des calages (E7, E8, capteur), dépassement encore inconnu : la pointe du plus long stylo
/// admis (60 mm) reste 20 mm au-dessus du rond ; un stylo plus court arrive plus haut (descente au bouton ou palpage)
float z_depart_e7();

/// Étape Z, à la main ou par le capteur (essai du 11/12 : « le plateau redescend trop ») : un dépassement connu et
/// plausible d fait partir 5 mm au-dessus du contact attendu (sinon de z_depart_e7()). La tête descend vite jusqu'à
/// z_libre (aucun stylo de la consigne + 10, ni plus long que d + 20, ne peut y toucher), puis par pas de 0,1 mm, force
/// surveillée : partir plus près n'arrive jamais plus vite sur la pointe
float z_depart_z(float d);
float z_libre(float d);

/// Maillage z[ix * ny + iy] (ix vers X, pas pas_x) recopié de source dans dest (tableaux distincts) avec
/// dest(p) = source(p + decalage) : interpolation bilinéaire, bords répétés. Nivellement à la buse, correction lue sous
/// la pointe du stylo
void decaler_maillage(const float *source, float *dest, uint8_t nx, uint8_t ny, float pas_x, float pas_y, Point decalage);

/// Empreinte d'un maillage : le maillage décalé de la séance stylo est-il encore celui de Marlin ?
uint32_t empreinte(const float *z, size_t n);

/// Réglage fin de l'appui (phase 2) : total après un pas, borné à ± appui_max
float borner_appui(float total, float pas);

// ---- Calage par le capteur de force (F1b, plan du 10/12, §9) ----

inline constexpr uint8_t seuil_defaut_g = 30; ///< force qui compte comme un contact ; Prusa palpe vers 125 g
inline constexpr uint8_t seuil_min_g = 5;
inline constexpr uint8_t seuil_max_g = 150;
inline constexpr uint8_t seuil_pas_g = 5;
/// Arrêt de sûreté (§5 du plan du 11/12, mine cassée à 2000 g) : force depuis le zéro pris pointe en l'air, jamais
/// depuis la tare d'un pas ; tout mouvement qui rapproche la pointe s'arrête là, la pointe est relevée de remontee
inline constexpr float force_max_g = 250.f;
inline constexpr float approche_vitesse = 4.f; ///< loin du contact attendu [mm/s], par pas de approche_pas
inline constexpr float approche_pas = 0.1f;
/// Passe fine (§5 bis, idée de l'utilisateur pour les stylos fragiles) : pas de 0,01 mm, attente, puis une moyenne de
/// quelques échantillons. La cellule donne 320 échantillons/s (HX717, 3,1 ms) ; un pas de 0,01 mm à 1 mm/s dure ~10 ms ;
/// 40 ms d'attente laissent le plateau et la cellule se poser (une douzaine d'échantillons passés), puis 4 frais
/// (12 ms) : ~65 ms par pas
inline constexpr float fine_vitesse = 1.f;
inline constexpr float fine_pas = 0.01f;
inline constexpr uint16_t fine_attente_ms = 40;
inline constexpr uint8_t fine_echantillons = 4;
/// Approche rapide (force surveillée, pas de approche_pas) jusqu'à fine_dessus au-dessus du contact attendu, puis fine
inline constexpr float fine_dessus = 2.f;
inline constexpr float remontee = 1.f; ///< après l'arrêt de sûreté
inline constexpr float releve_sortie = 2.f; ///< à toute sortie d'un calage sans contact voulu (arrêt, « à la main »…)
/// Course sans la cellule (§5) : le calage Z par le capteur exige un dépassement connu (le dernier calage réussi) ; la
/// buse ne descend jamais plus de course_sous_attendu sous ce contact attendu. À la main, l'étape part fenetre_dessus
/// au-dessus
inline constexpr float course_sous_attendu = 3.f;
inline constexpr float fenetre_dessus = 5.f;

/// Zéro en l'air (§5 bis) : moyenne et bruit sur zero_ms, pointe en l'air, tête immobile ; trop agité : une fois de plus
/// sur zero_long_ms
inline constexpr uint16_t zero_ms = 500;
inline constexpr uint16_t zero_long_ms = 1500;
/// Relecture R4, corrigée après la bêta .49 (« le capteur ne sent pas le stylo » juste après « Stylo détecté : 87 g ») :
/// le zéro lisait par WaitBarrier(), qui attend un échantillon pris après l'appel (1,5 période en moyenne) : ~100
/// échantillons en 0,5 s au lieu de 160, idle() compris, souvent moins de 100 : refus à tort. La vie se juge sur la
/// cadence réelle de la cellule (320/s) : ses échantillons ont continué d'arriver pendant au moins 80 % de la fenêtre,
/// on en a lu au moins le quart, et ils varient (écart-type brut non nul)
inline constexpr float cellule_hz = 320.f;
inline constexpr uint16_t pose_voie_ms = 30; ///< passage en haute précision : la voie se pose, échantillons jetés
enum class Vie : uint8_t {
    vivante,
    peu, ///< trop peu d'échantillons (cellule qui ne répond plus)
    figee, ///< une seule valeur (cellule figée)
};
/// n échantillons distincts lus, leur écart-type brut, l'intervalle couvert par leurs horodatages, sur une fenêtre de ms
constexpr Vie vie_cellule(uint32_t n, float sigma_brut, uint32_t duree_us, uint32_t ms) {
    const uint32_t attendus = uint32_t(float(ms) * cellule_hz / 1000);
    if (duree_us < ms * 800u || n * 4 < attendus) {
        return Vie::peu;
    }
    return sigma_brut > 0 ? Vie::vivante : Vie::figee;
}
/// Seuil de contact d'après le bruit σ [g] : 3 σ, 5 g au moins, jamais plus que la moitié de la pression visée
constexpr float seuil_bruit(float sigma, float pression) {
    const float s = 3 * sigma > 5.f ? 3 * sigma : 5.f;
    return s < pression / 2 ? s : pression / 2;
}
/// Le bruit dépasse le quart de la pression visée : la pression ne se lirait pas
constexpr bool trop_agite(float sigma, float pression) {
    return sigma > pression / 4;
}
/// Limite de sûreté proportionnée (§5 bis) : le plus petit de 250 g et du plus grand de 3 × la pression visée et 60 g
constexpr float limite_pression(float pression) {
    const float l = 3 * pression > 60.f ? 3 * pression : 60.f;
    return l < force_max_g ? l : force_max_g;
}
inline constexpr float rond_haut = 11.f; ///< dessus du rond, au-dessus de la tôle
inline constexpr float rond_haut_tolerance = 1.5f;
inline constexpr float rond_diametre = 10.f;
inline constexpr float rond_diametre_tolerance = 1.5f;
inline constexpr float sous_le_dessus = 1.5f; ///< autour du rond, la pointe ne descend jamais plus bas que dessus − 1,5
/// Profondeur d'un toucher sous le dessus du rond (remarque de l'utilisateur : « les feutres… des pointes où le plastique
/// commence ») : juste de quoi sentir un contact franc (la compression du seuil, d'après la souplesse mesurée au calage
/// Z) plus une marge ; au plus sous_le_dessus, au moins 0,3 mm. Une pointe libre plus longue que cette profondeur ne
/// laisse jamais son cône toucher le bord du rond
inline constexpr float toucher_marge = 0.2f;
inline constexpr float toucher_min = 0.3f;
/// course : mm entre le premier contact (seuil) et la pression visée au calage Z ; ≤ 0 ou inconnue : sous_le_dessus
constexpr float profondeur_toucher(float course, float seuil, float pression) {
    if (!(course > 0) || !(pression > seuil)) {
        return sous_le_dessus;
    }
    const float p = course * seuil / (pression - seuil) + toucher_marge;
    return p < toucher_min ? toucher_min : p > sous_le_dessus ? sous_le_dessus : p;
}
/// Le rond vu par la pointe (remarque des feutres) : une pointe large ou un cône le font paraître plus grand, mais
/// symétrique, le centre reste juste ; refus seulement d'un rond absurde (trop petit, trop grand, ou ovale)
inline constexpr float rond_diametre_max = 13.5f;
inline constexpr float rond_symetrie = 1.f;
constexpr bool rond_plausible(float dx, float dy) {
    const auto dans = [](float d) { return d >= rond_diametre - rond_diametre_tolerance && d <= rond_diametre_max; };
    return dans(dx) && dans(dy) && dx - dy <= rond_symetrie && dy - dx <= rond_symetrie;
}

/// Contact sous la pointe (STY-01) : la force dans un sens ou dans l'autre (sur la machine, la pointe qui appuie donne
/// une force négative : −80 g pour une bonne pression), ou force_max_g
constexpr bool contact(float f, float seuil) {
    return f >= seuil || -f >= seuil || f >= force_max_g || -f >= force_max_g;
}

/// Test du doigt (STY-01), avant le premier calage par le capteur. C1 (seconde relecture du 13/12) : le critère était
/// faible (2 × seuil, 10 g possibles) et le test ne se refaisait pas après un changement de pièce. Maintenant : une poussée
/// nette, au moins doigt_poussee() (le plus grand de 2 × seuil et de la moitié de la pression visée), dans un sens ou dans
/// l'autre, puis le relâchement avant tout mouvement : la tête ne part plus vers la poche pendant que le doigt pousse (R-c)
constexpr float doigt_poussee(float seuil, float pression) {
    return 2 * seuil > pression / 2 ? 2 * seuil : pression / 2;
}
/// T181 (bêta .51 : « ça ne marche pas en touchant la pointe du stylo, il faut toucher la buse ») : le relâchement de C1
/// était un échantillon sous le seuil (5 g au moins) depuis le zéro pris avant le test. Une pointe tenue par une bague
/// imprimée ne revient pas toujours à 5 g près (le stylo ou la pièce garde un peu de la poussée ; la cellule dérive pendant
/// que la buse refroidit) : le test ne finissait jamais ; et une poussée sur la buse passait si sa force traversait zéro
/// (zéro faussé). Maintenant, poussée et relâchement se comptent depuis le repos (la force pointe libre, donnée par une
/// première fenêtre calme, puis suivie tant que rien ne pousse : la dérive et un zéro pris doigt posé ne trompent plus ;
/// aucune poussée n'est comptée avant cette première fenêtre), et le relâchement est une force revenue à
/// moins de la moitié de la poussée du repos, et calme : dans une bande de 2 × seuil pendant doigt_calme_ms. Un doigt
/// posé sur une pointe tenue par une pièce raide (2000 g/mm) ne garde pas sa force dans 10 g pendant 0,3 s : le calme dit
/// qu'il est parti, mieux qu'un échantillon de passage sous le seuil. La poussée demandée ne change pas
inline constexpr uint16_t doigt_calme_ms = 300;
/// L'écran montre « Ne touchez pas le stylo. » tant de temps avant le zéro du test (puis pendant ses 0,5 s)
inline constexpr uint16_t doigt_attente_ms = 1000;
/// C1 (relecture du lot 52) : le repos suivait chaque palier calme de 0,3 s ; une poussée montée lentement (moins de
/// 30 g/s, en regardant le chiffre) le déplaçait avec elle, aucune poussée n'était comptée, le lâcher comptait comme une
/// poussée, « Lâchez la pointe » restait sans fin, et une nouvelle poussée tenue faisait réussir le test doigt posé.
/// Après la première fenêtre calme, le repos ne suit plus la pointe libre que de doigt_repos_gps au plus ; une poussée
/// vue sans relâchement pendant doigt_lacher_ms fait reprendre le test depuis « Ne touchez pas le stylo » (zéro neuf)
inline constexpr float doigt_repos_gps = 2.f;
inline constexpr uint16_t doigt_lacher_ms = 3000;
/// C2 (relecture du lot 52) : une seule lecture au-delà de la poussée suffisait (porte claquée, table heurtée, doigt qui
/// frôle la buse : 45 g pour 80 g visés, 11 g pour 20 g visés, puis 0,3 s de calme, et le test réussissait). La poussée
/// doit être tenue doigt_tenue_ms, toutes les lectures au-delà de la poussée demandée, du même côté
inline constexpr uint16_t doigt_tenue_ms = 100;
enum class Doigt : uint8_t {
    attendre,
    reussi, ///< poussée vue, puis relâchée
    reprendre, ///< poussée vue, jamais relâchée : tout reprendre depuis « Ne touchez pas le stylo »
};
struct TestDoigt {
    bool pousse = false; ///< la poussée a été vue
    bool connu = false; ///< une fenêtre calme a donné le repos : pas de poussée comptée avant (un zéro faussé n'en est pas une)
    float repos = 0; ///< force pointe libre [g] : la première fenêtre calme, puis suivie de doigt_repos_gps au plus
    bool fenetre = false; ///< une fenêtre calme est ouverte
    uint32_t depuis = 0; ///< son début [ms]
    float bas = 0, haut = 0; ///< sa bande
    bool lu = false; ///< une lecture a déjà été faite
    uint32_t vu = 0; ///< heure de la lecture d'avant [ms]
    uint32_t pousse_vue = 0; ///< heure de la poussée vue [ms]
    int8_t serie = 0; ///< C2 : côté (−1, +1) des lectures au-delà de la poussée, de suite ; 0 : la dernière en deçà
    uint32_t serie_depuis = 0; ///< heure de la première d'entre elles [ms]
    /// f : force depuis le zéro en l'air [g] ; ms : ticks_ms()
    constexpr Doigt lire(float f, float seuil, float pression, uint32_t ms) {
        const float p = doigt_poussee(seuil, pression);
        const float dt = lu ? float(ms - vu) / 1000 : 0.f; // s depuis la lecture d'avant
        lu = true;
        vu = ms;
        if (!fenetre || f < haut - 2 * seuil || f > bas + 2 * seuil) { // hors de la bande : une nouvelle fenêtre part de f
            fenetre = true;
            depuis = ms;
            bas = haut = f;
        } else {
            bas = f < bas ? f : bas;
            haut = f > haut ? f : haut;
        }
        const bool calme = ms - depuis >= doigt_calme_ms;
        if (!pousse) {
            if (calme) {
                const float milieu = (bas + haut) / 2, pas = doigt_repos_gps * dt; // C1 : lentement, après la première fenêtre
                repos = !connu ? milieu : milieu - repos > pas ? repos + pas : repos - milieu > pas ? repos - pas : milieu;
                connu = true;
            }
            const float e = f - repos;
            const int8_t cote = connu && contact(e, p) ? (e > 0 ? 1 : -1) : 0;
            if (cote != serie) { // en deçà, ou de l'autre côté : la série repart
                serie = cote;
                serie_depuis = ms;
            } else if (cote != 0 && ms - serie_depuis >= doigt_tenue_ms) {
                pousse = true;
                pousse_vue = ms;
                fenetre = false; // le calme du relâchement se compte après la poussée
            }
            return Doigt::attendre;
        }
        if (calme && !contact(f - repos, p / 2)) {
            return Doigt::reussi;
        }
        return ms - pousse_vue >= doigt_lacher_ms ? Doigt::reprendre : Doigt::attendre;
    }
};

/// Calage Z par la pression (§4 du plan du 11/12) : après le contact, des pas fins jusqu'à cette force sur la pointe ;
/// réglage sur « Stylo i sur n », ou M2021 Q<g> pour un stylo
inline constexpr uint8_t pression_defaut_g = 80;
inline constexpr uint8_t pression_min_g = 10; ///< §5 bis : stylos à pointe fine
inline constexpr uint8_t pression_max_g = 200;
inline constexpr uint8_t pression_pas_g = 10;
/// Sous le premier contact, la pointe ne descend jamais plus : pression pas atteinte, calage à la main
inline constexpr float pression_course_max = 2.f;
/// Pression visée pour un stylo : q (M2021 Q, absent : < 0), sinon le réglage ; toujours dans 20 à 200 g
constexpr uint8_t pression_visee(int32_t q, uint8_t reglage) {
    const int32_t g = q < 0 ? reglage : q;
    return uint8_t(g < pression_min_g ? pression_min_g : g > pression_max_g ? pression_max_g : g);
}

// ---- Palpage pas à pas (§5 du plan du 11/12) : la logique, sans Marlin ni cellule, testée contre un ressort ----

/// Un palpage : la buse descend par pas, la force est lue mouvement fini ; s'arrête à but, à la limite de 250 g, à la
/// course z_bas (qui ne dépend pas de la cellule), ou apres_contact sous le premier contact
struct Palpage {
    float z_bas; ///< la buse ne descend jamais plus bas, quoi que dise la cellule
    float z_fin; ///< en dessous (ou après un premier contact) : pas de fine_pas ; au-dessus : approche_pas
    float seuil; ///< contact [g], sur f
    float but; ///< arrêt réussi [g], sur f : la pression visée, ou le seuil pour un toucher
    float apres_contact; ///< course permise sous le premier contact [mm]
    float limite = force_max_g; ///< arrêt de sûreté [g] sur f_abs (limite_pression)
    float pas_loin = approche_pas; ///< pas au-dessus de z_fin (pas_approche)
    float vitesse_max = 10.f; ///< plafond de l'approche en un mouvement [mm/s] (vitesse_sure ne dépasse jamais 10)
};

/// Pas loin du contact (relecture D-A, raideur inconnue) : un pas ne doit pas, à lui seul, dépasser la limite sur un ressort
/// de 2000 g/mm : limite / 2000, entre 0,02 et 0,1 mm (0,1 pour 80 g visés, 0,03 pour 20 g)
constexpr float pas_approche(float limite) {
    const float p = limite / 2000;
    return p < 0.02f ? 0.02f : p > approche_pas ? approche_pas : p;
}
enum class Suite : uint8_t {
    descendre, ///< un pas de plus, jusqu'à z
    atteint, ///< but atteint
    trop_fort, ///< |force depuis le zéro en l'air| ≥ force_max_g : relever de remontee, le dire
    course, ///< z_bas atteint sans but : rien senti où on l'attendait
    pas_atteint, ///< apres_contact sous le premier contact sans but
};
struct PasSuivant {
    Suite suite;
    float z;
};
/// Le pas suivant à la buse en z (natif) ; f : force pour le contact et le but (depuis le zéro en l'air, ou depuis la
/// tare d'un pas à la main) ; f_abs : depuis le zéro en l'air (la limite) ; z_contact : premier contact vu (NAN avant),
/// tenu par l'appelant d'un pas à l'autre
PasSuivant palper_pas(const Palpage &p, float z, float f, float f_abs, float &z_contact);

/// Calage Z par le capteur, dépassement attendu d_connu (le dernier calage réussi) : rapide jusqu'à 2 mm au-dessus, puis
/// fin ; seuil : seuil_bruit() ; limite : limite_pression()
Palpage palpage_z(float d_connu, float seuil, float pression);
/// T185, R6 (relecture du lot 52) : la course faite sous le contact attendu avant « Stylo pas senti N mm sous le contact
/// attendu » (3 mm, ou moins pour un stylo très court : Z 7), en mm entiers ; 0 sous 1 mm (l'écran dit « moins d'1 mm »)
int16_t course_montree(float d_connu);

/// T178 : un dépassement connu (le dernier calage réussi) est-il plausible ? Sinon, premier calage
constexpr bool depassement_valide(float d) {
    return d >= depassement_min && d <= depassement_max;
}
/// C1 (seconde relecture du 13/12) : au premier calage, le contact est toujours pris par l'approche en un mouvement ;
/// plafonnée à 3 mm/s, l'arrêt dépasse le seuil d'environ 90 g sur 2000 g/mm (contre la limite à 7,8 mm/s), 84 mm en
/// environ 30 s
inline constexpr float premier_vitesse_max = 3.f;
/// T178 (13/12 : plus de « Premier calage à la main ») : aucun dépassement connu. Le palpage part de z_depart_e7() (91 :
/// la pointe du plus long stylo admis, 60 mm, y est 31 mm au-dessus de la tôle, aucun stylo de 7 à 60 mm n'y touche) ;
/// l'approche surveillée descend jusqu'au contact, Z 7 au plus bas (R7 : la seule course qui ne dépend pas de la
/// cellule, faute d'attendu) ; passe fine seulement après le contact ; même seuil, même pression visée, même course après
/// le contact, même limite depuis le zéro en l'air que le calage connu (palpage_z)
Palpage palpage_premier(float seuil, float pression);

// ---- Calage de la hauteur sur la feuille (T176 : le « carré blanc » de l'utilisateur est la feuille) ----

/// Où se cale la hauteur par le capteur
enum class LieuZ : uint8_t {
    poche, ///< la poche de la base : anciens fichiers, point absent ou faux
    feuille, ///< au point de M2021 X Y (le premier point du premier trait), après le calage X/Y
};
/// M2021 X Y, en mm de la feuille (NaN : absent) : la feuille si les deux sont donnés et dans la boîte du dessin (le
/// papier est dessous : les barres du cadre restent hors de la boîte, R4) ; sinon la poche
constexpr LieuZ lieu_calage_z(const Rect &boite, float x, float y) {
    return x >= boite.x0 && x <= boite.x1 && y >= boite.y0 && y <= boite.y1 ? LieuZ::feuille : LieuZ::poche;
}
/// Buse quand la pointe est au point p de la feuille ; buse_au_rond : le calage X/Y (le passage de butees() et decalages())
constexpr Point buse_sur_feuille(Point buse_au_rond, Point p) {
    return { buse_au_rond.x + coin_feuille.x + p.x, buse_au_rond.y + coin_feuille.y + p.y };
}
/// Sur la feuille, la poche vient de donner le dépassement : le contact est attendu à mieux que 1 mm (le papier, l'écart du
/// maillage entre la poche et le point, une feuille qui gondole). Passe fine dès feuille_dessus au-dessus de l'attendu ;
/// jamais plus de feuille_course dessous (la tôle est sous le papier : seule la cellule ou la limite y mènerait)
inline constexpr float feuille_dessus = 0.5f;
inline constexpr float feuille_course = 1.f;
/// Écart admis entre le contact sur la feuille et l'attendu ; au-delà, le papier n'est pas où on le croit
inline constexpr float feuille_ecart_max = 1.f;
/// Palpage sur la feuille ; attendu : Z natif de la buse, pointe sur le papier (dépassement de la poche + papier)
Palpage palpage_feuille(float attendu, float seuil, float pression);
/// Dépassement lu sur la feuille, papier déduit (z_contact − papier : le fichier pose Z100 sur le papier, decalages()) ;
/// NaN si le contact est à plus de feuille_ecart_max de l'attendu (d_poche + papier), ou inconnu. A6 (relecture du
/// 13/12) : plus jamais la valeur de la poche à la place : une feuille 1,2 mm plus haute (carton, pile, pas à plat) ferait
/// appuyer la pointe 1,2 mm de plus (2,4 kg sur 2000 g/mm, la mine casse) ; le calage s'arrête et le dit
float depassement_feuille(float d_poche, float z_contact);
/// A6 : de combien la feuille est plus haute que prévu [mm, arrondi, au moins 1] quand depassement_feuille() la refuse
/// parce qu'elle est plus haute ; 0 sinon
int16_t feuille_plus_haute_mm(float d_poche, float z_contact);

/// Mouvement continu surveillé (bêta .49 : « la montée est saccadée », « faire confiance à l'utilisateur ») : un appui à
/// la main, un toucher du rond ou l'approche du palpage est un seul mouvement ; la cellule est lue à chaque échantillon et
/// le mouvement s'arrête net au seuil de contact (ou à la limite). Entre le seuil dépassé et les moteurs arrêtés : un
/// échantillon (3,1 ms), son horodatage d'une période plus tôt (3,1 ms), un tour d'idle() (quelques ms), l'arrêt (moins
/// de 1 ms) : ~10 ms ; arret_latence_s en garde la moitié de plus en marge (relecture de stylo-main)
inline constexpr float arret_latence_s = 0.015f;
/// Plus que cela sans échantillon frais en plein mouvement : la cellule s'est tue, arrêt net
inline constexpr uint16_t fraicheur_ms = 20;
/// Raideur supposée du stylo dans sa bague et du plateau (relecture D-A) : la machine dira la vraie
inline constexpr float raideur_ref = 2000.f;
inline constexpr float vitesse_xy_main = 10.f; ///< un pas X/Y à la main, la limite surveillée (l'arrêt net sous le jerk de 8)
/// Vitesse vers la pointe telle que le dépassement dû à l'arrêt (v × arret_latence_s) reste sous la limite sur
/// raideur_ref, le seuil compris : entre 1 et 10 mm/s (7,8 pour 80 g visés, 1,8 pour 20 g). T184 (bêta .51 : « quand on
/// monte le plateau à la main, au bout d'un moment la vitesse diminue ; je veux qu'elle soit constante ») : au calage à la
/// main, la même vitesse aussi après le contact (avant : 1 mm/s), la limite seule arrêtant alors ; l'arrêt partant de la
/// limite, la force atteint au pire limite + (limite − seuil) sur raideur_ref : 475 g pour 80 g visés (avant : 270 g),
/// 495 g au plus (200 g visés), toujours sous 2 × force_max_g
constexpr float vitesse_sure(float limite, float seuil) {
    const float v = (limite - seuil) / (raideur_ref * arret_latence_s);
    return v < 1.f ? 1.f : v > 10.f ? 10.f : v;
}
/// Dépassement [mm] entre le seuil franchi et l'arrêt, à v mm/s
constexpr float depassement_arret(float v) {
    return v * arret_latence_s;
}
/// R3 (relecture du lot 52) : T184 à vitesse_sure donnait, après le contact, 475 g sur 2000 g/mm et 15 ms de retard, 710 g
/// sur 4000 g/mm (la nouvelle pièce est sans doute plus raide). La vitesse constante voulue par l'utilisateur reste, mais
/// une seule pour tout le geste du calage à la main : la moitié de vitesse_sure, 1 mm/s au moins (la vitesse d'avant T184
/// après le contact). Pic à l'arrêt sur la limite : limite + (limite − seuil) / 2 sur raideur_ref (358 g pour 80 g visés)
constexpr float vitesse_main(float limite, float seuil) {
    const float v = vitesse_sure(limite, seuil) / 2;
    return v < 1.f ? 1.f : v;
}

inline constexpr float au_dessus_du_rond = 1.f; ///< pointe entre deux touchers
/// R4 (relecture du lot 52) : la tare de chaque toucher (T182b) venait 30 ms après le trajet X/Y (Prusa attend 300 ms avant
/// un palpage, Z_FIRST_PROBE_DELAY) ; et le premier contact fixe « haut » et « bas » pour toute la recherche : un faux
/// contact en l'air arrêtait tous les touchers suivants au-dessus du rond. Attente avant la tare, et un contact impossible
/// fait refaire ce toucher (deux fois au plus ; ensuite la recherche s'arrête, calage à la main)
inline constexpr uint16_t toucher_pose_ms = 200;
inline constexpr float contact_marge_haut = 0.5f;
inline constexpr uint8_t toucher_refaits_max = 2;
/// z : la buse à l'arrêt du toucher ; dessus : un premier contact a été senti ; dessus_max : la buse quand la pointe est sur
/// le plus haut dessus possible du rond (d + 12,5) ; haut : la buse entre deux touchers (le dessus senti + 1 mm). Impossible
/// avant le premier contact : plus haut que dessus_max ; ensuite : à moins de 0,5 mm sous « haut »
constexpr bool contact_impossible(float z, bool dessus, float dessus_max, float haut) {
    return dessus ? z > haut - contact_marge_haut : z > dessus_max;
}
inline constexpr float bord_pas = 1.f; ///< recherche d'un bord, puis affinage entre le dernier contact et le premier vide
inline constexpr float bord_pas_fin = 0.25f;
inline constexpr float bord_max = rond_diametre + rond_diametre_tolerance + 1; ///< pas de bord si loin (départ au bord du rond) : ce n'est pas le rond
inline constexpr float spirale_pas = 4.f; ///< 3 × 3 points à ± 4 mm : un rond de 10 mm est touché jusqu'à ± 6 mm

/// Un toucher à la verticale d'un point : la pointe a touché, n'a rien touché, ou le calage s'arrête (arrêt, « À la main »)
enum class Toucher : uint8_t {
    contact,
    vide,
    erreur,
};

enum class Recherche : uint8_t {
    ok,
    introuvable, ///< aucun contact dans la spirale
    diametre, ///< diamètre mesuré hors de 10 ± 1,5 mm, ou pas de bord : « Calage à refaire »
    erreur,
};

struct Rond {
    Point centre;
    float diametre_x, diametre_y;
};

/// Décalage du point i de la recherche en spirale (0 : le point de départ), du plus proche au plus loin ; i < spirale_points
inline constexpr uint8_t spirale_points = 9;
Point spirale(uint8_t i);

namespace detail {

    struct Bord {
        Recherche r;
        float d; ///< distance du bord au point de départ (milieu entre le dernier contact et le premier vide)
    };

    /// Depuis p (sur le rond), vers u (vecteur unitaire) : pas de 1 mm jusqu'au premier vide, puis de 0,25 mm entre le
    /// dernier contact et lui
    template <class F>
    Bord bord(F &touche, Point p, Point u) {
        const auto a = [&](float d) { return touche(Point { p.x + u.x * d, p.y + u.y * d }); };
        float contact = 0, vide = bord_pas;
        for (;; vide += bord_pas) {
            if (vide > bord_max) {
                return { Recherche::diametre, 0 };
            }
            const Toucher t = a(vide);
            if (t == Toucher::erreur) {
                return { Recherche::erreur, 0 };
            }
            if (t == Toucher::vide) {
                break;
            }
            contact = vide;
        }
        for (float d = contact + bord_pas_fin; d < vide - bord_pas_fin / 2; d += bord_pas_fin) {
            const Toucher t = a(d);
            if (t == Toucher::erreur) {
                return { Recherche::erreur, 0 };
            }
            if (t == Toucher::vide) {
                vide = d;
                break;
            }
            contact = d;
        }
        return { Recherche::ok, (contact + vide) / 2 };
    }

    /// Les deux bords le long de u depuis p : centre de la corde (le long de u) et longueur
    template <class F>
    Recherche corde(F &touche, Point p, Point u, Point &centre, float &longueur) {
        const Bord plus = bord(touche, p, u);
        if (plus.r != Recherche::ok) {
            return plus.r;
        }
        const Bord moins = bord(touche, p, Point { -u.x, -u.y });
        if (moins.r != Recherche::ok) {
            return moins.r;
        }
        const float milieu = (plus.d - moins.d) / 2;
        centre = { p.x + u.x * milieu, p.y + u.y * milieu };
        longueur = plus.d + moins.d;
        return Recherche::ok;
    }

} // namespace detail

/// Centre du rond, cherché autour de depart avec touche(Point) -> Toucher (repère quelconque, celui de touche) : spirale
/// jusqu'au premier contact, corde en X, corde en Y par le milieu trouvé, puis de nouveau en X par le centre (les deux
/// dernières cordes passent par le centre : ce sont des diamètres), contrôle du diamètre
template <class F>
Recherche chercher_rond(Point depart, F &&touche, Rond &rond) {
    Point p {};
    uint8_t i = 0;
    for (; i < spirale_points; ++i) {
        const Point s = spirale(i);
        p = { depart.x + s.x, depart.y + s.y };
        const Toucher t = touche(p);
        if (t == Toucher::erreur) {
            return Recherche::erreur;
        }
        if (t == Toucher::contact) {
            break;
        }
    }
    if (i == spirale_points) {
        return Recherche::introuvable;
    }
    float corde_x = 0;
    for (const Point u : { Point { 1, 0 }, Point { 0, 1 }, Point { 1, 0 } }) {
        float longueur = 0;
        if (const Recherche r = detail::corde(touche, p, u, p, longueur); r != Recherche::ok) {
            return r;
        }
        (u.x != 0 ? corde_x : rond.diametre_y) = longueur;
    }
    rond.centre = p;
    rond.diametre_x = corde_x;
    return rond_plausible(rond.diametre_x, rond.diametre_y) ? Recherche::ok : Recherche::diametre;
}

/// Recherche rapide (§4 du plan du 11/12 : « toujours la calibration du stylo, il a peut-être changé ») : le centre à
/// ± 1 mm de connu, chaque bord entre rapide_dedans et rapide_dehors du point de départ
inline constexpr float rapide_dedans = rond_diametre / 2 - 2.f; ///< rayon de 4,25 à 5,75 (diamètre 10 ± 1,5), ± 1 mm
inline constexpr float rapide_dehors = rond_diametre / 2 + 2.f;
inline constexpr float rapide_precision = 0.5f; ///< un bord à ± 0,25 mm, le centre (moyenne de deux bords) mieux

/// Centre du rond, connu à peu près (dernier calage) : un toucher sur connu, puis les deux bords en X, et les deux bords
/// en Y par le milieu trouvé en X (le milieu d'une corde est sur l'axe du rond) ; chaque bord encadré (contact à
/// rapide_dedans, vide à rapide_dehors) puis 3 dichotomies : 21 touchers. Un encadrement faux : introuvable, le rond
/// n'est pas où on l'attend (recherche complète : chercher_rond)
template <class F>
Recherche chercher_rond_rapide(Point connu, F &&touche, Rond &rond) {
    const Toucher t0 = touche(connu);
    if (t0 != Toucher::contact) {
        return t0 == Toucher::erreur ? Recherche::erreur : Recherche::introuvable;
    }
    Point p = connu;
    float longueur[2] {};
    for (uint8_t axe = 0; axe < 2; ++axe) {
        const Point u = axe == 0 ? Point { 1, 0 } : Point { 0, 1 };
        float bord[2] {};
        for (uint8_t i = 0; i < 2; ++i) {
            const float s = i == 0 ? 1.f : -1.f;
            const auto a = [&](float d) { return touche(Point { p.x + s * u.x * d, p.y + s * u.y * d }); };
            float dedans = rapide_dedans, dehors = rapide_dehors;
            const Toucher td = a(dedans);
            const Toucher tf = td == Toucher::contact ? a(dehors) : td;
            if (td == Toucher::erreur || tf == Toucher::erreur) {
                return Recherche::erreur;
            }
            if (td != Toucher::contact || tf != Toucher::vide) {
                return Recherche::introuvable;
            }
            while (dehors - dedans > rapide_precision) {
                const float m = (dedans + dehors) / 2;
                const Toucher tm = a(m);
                if (tm == Toucher::erreur) {
                    return Recherche::erreur;
                }
                (tm == Toucher::contact ? dedans : dehors) = m;
            }
            bord[i] = (dedans + dehors) / 2;
        }
        const float milieu = (bord[0] - bord[1]) / 2;
        p = { p.x + u.x * milieu, p.y + u.y * milieu };
        longueur[axe] = bord[0] + bord[1];
    }
    rond = { p, longueur[0], longueur[1] };
    return rond_plausible(rond.diametre_x, rond.diametre_y) ? Recherche::ok : Recherche::introuvable;
}

// ---- Porte et poids du stylo (F1c) ----

/// Mesure de l'utilisateur du 11/12 (fiche T120) : porte-stylo monté, la tête tout à l'avant tape la porte fermée de 5 à
/// 10 cm. Porte fermée, la buse ne va pas à moins de zone_avant_porte de l'avant de sa course (Y_MIN_POS). A7 (relecture
/// du 13/12) : depuis T172, cette marge porte seule la sûreté (porte fermée, le tracé continue jusqu'à elle) ; à 100 mm,
/// elle ne gardait rien sur les « 10 cm » de l'utilisateur (le fichier 3D dit 62 mm devant la buse, pas la machine) :
/// 120 mm, le sens sûr, en attendant la mesure sur la machine (STYLO.md §4 : comment la mesurer). T187e (relecture C1) :
/// un mouvement déjà parti vers la zone n'est arrêté net qu'après porte_stable_ms et un tour de boucle, sans freinage ;
/// à la vitesse du tracé, la tête avance encore de v × (30 ms + un tour) + le recul : 12 mm de plus (200 mm/s × 40 ms, le
/// recul en plus). La zone vaudra Y_c − Y_MIN_POS + 20 + v_max × (30 ms + un tour) + recul, Y_c mesuré. Une pièce plus
/// courte devant ne change que cette constante
inline constexpr float zone_avant_porte = 132.f;
/// T175 (sûreté de tous les départs automatiques du mode stylo ; T179 : plus aucun en impression 3D) : porte ouverte, la
/// tête ne part qu'après le décompte « Départ dans 3 s », avec « Annuler » : la main de l'utilisateur est encore à la
/// porte. Refermée pendant le décompte, on recommence (une porte qui rebondit ne relance rien)
inline constexpr uint16_t porte_decompte_ms = 3000;
/// T179, R2 : avant l'origine d'une impression 3D, « Retirez la vis du stylo. » attend 10 min au plus : la buse et le
/// plateau chauffent pendant ce temps (le G-code de départ de Prusa chauffe avant son origine) ; puis l'impression s'arrête
inline constexpr uint32_t attente_vis_ms = 10u * 60u * 1000u;
/// A2 (relecture du 13/12) : le décompte n'avance que s'il est à l'écran. L'écran du guide le confirme à chaque tour (LOOP,
/// toutes les 100 ms) où il le montre depuis un dessin au moins, sans dialogue par-dessus, écran allumé ; Marlin ne compte
/// que si la dernière confirmation a moins de decompte_vu_ms, et recommence à 3 s sinon (sous une boîte de message, une
/// machine à états de Prusa, l'écran éteint : rien ne part)
inline constexpr uint16_t decompte_vu_ms = 500;
/// vu : ticks_ms() de la dernière confirmation de l'écran (0 : aucune) ; maintenant : ticks_ms()
constexpr bool decompte_visible(uint32_t vu, uint32_t maintenant) {
    return vu != 0 && maintenant - vu < decompte_vu_ms;
}
/// R-a (seconde relecture du 13/12) : le décompte avait une traîne de 500 ms (une boîte de Prusa posée sur le guide à 2,6 s,
/// le départ partait 0,4 s plus tard sous elle). À l'instant du départ, la confirmation doit avoir moins de
/// decompte_depart_ms (une confirmation par tour de 100 ms) ; sinon on attend la suivante (au-delà de 500 ms, il repart de 3 s)
inline constexpr uint16_t decompte_depart_ms = 150;
constexpr bool decompte_frais(uint32_t vu, uint32_t maintenant) {
    return vu != 0 && maintenant - vu < decompte_depart_ms;
}
/// Secondes montrées pendant le décompte : le reste [ms] arrondi au-dessus (3, 2, 1) ; 0 à la fin
constexpr int16_t secondes_restantes(int32_t reste_ms) {
    return reste_ms > 0 ? int16_t((reste_ms + 999) / 1000) : 0;
}

/// R8, C6 (relectures du 13/12) : le capteur de porte est lu brut sur l'ADC (door_sensor.cpp, sans filtre). Deux lectures
/// du même capteur, dans le sens sûr de chacune :
/// - pour les protections (butée avant, attente de la porte, refus d'origine et de reprise) : « fermée » est prise dès la
///   première lecture fermée ; un autre état (ouverte, capteur absent) seulement après porte_stable_lectures lectures
///   pareilles de suite couvrant porte_stable_ms : c'est aussi ce qui lève la butée et lance le décompte. Un capteur
///   intermittent (des lectures « ouverte » glissées dans « fermée ») garde la porte vue fermée (C6 : avant, la porte
///   restait vue ouverte, plus de butée ni d'attente) ;
/// - pour l'arrêt net (STY-03, STY-09) : fermée_stable, « fermée » lue sans interruption pendant porte_stable_ms en
///   porte_stable_lectures lectures au moins : une lecture parasite « fermée » n'arrête pas un tracé (R8).
/// 30 ms : une porte qu'on ferme met des centaines de ms à aller du capteur à la position où la vis du stylo la
/// toucherait ; l'arrêt net vient au plus 30 ms plus tard, la butée tout de suite
inline constexpr uint16_t porte_stable_ms = 30;
inline constexpr uint8_t porte_stable_lectures = 3;
inline constexpr uint8_t porte_fermee_lue = 2; ///< buddy::DoorSensor::State::door_closed (vérifié dans stylo_od3d.cpp)
struct FiltrePorte {
    static constexpr uint8_t inconnu = 0xff;
    uint8_t etat = inconnu; ///< pour les protections (buddy::DoorSensor::State) ; la première lecture est prise telle quelle
    uint8_t candidat = inconnu; ///< un autre état que « fermée », lu mais pas encore pris
    uint8_t n = 0; ///< lectures pareilles du candidat, de suite
    uint32_t depuis = 0; ///< heure [ms] de la première d'entre elles
    uint8_t n_fermee = 0; ///< lectures « fermée » de suite
    uint32_t fermee_depuis = 0; ///< heure [ms] de la première d'entre elles
    bool fermee_stable = false; ///< pour l'arrêt net : « fermée » sans interruption depuis porte_stable_ms
    /// brut : la lecture du capteur ; ms : ticks_ms() ; rend l'état pour les protections
    uint8_t lire(uint8_t brut, uint32_t ms);
};

/// T172 (bêta .50 : « si la tête d'impression va jusque-là il faut stopper, sinon ne pas stopper ») : porte fermée
/// pendant le tracé, porte-stylo monté. La zone avant est Y < y_porte (Y natif de la buse), la butée avant est à y_porte.
/// - y_vol : le plus petit Y de tout ce qui est déjà parti : la tête, les blocs du planificateur, le reste du mouvement
///   en cours de découpe. Dans la zone, ou inconnu (NaN) : arrêter net (STY-03) ; ce qui est en file ne s'attend pas ;
/// - y_neuf : le plus petit Y du mouvement qui va être donné au planificateur, de son départ à son but (NaN : aucun,
///   appel de la boucle). Dans la zone : il attend la porte (le planificateur finit ce qui est en file, tout hors de la
///   zone), puis repart seul. La butée ne le rogne donc jamais ;
/// - sinon : continuer (rien ne va dans la zone, la butée ne touche à rien).
enum class Porte : uint8_t {
    continuer,
    attendre,
    arreter,
};
constexpr Porte decider_porte(float y_vol, float y_neuf, float y_porte) {
    if (!(y_vol >= y_porte)) {
        return Porte::arreter;
    }
    return y_neuf < y_porte ? Porte::attendre : Porte::continuer;
}

/// T172 : le plus petit Y [mm] du chemin que la file du planificateur doit encore faire, relue depuis sa tête : y_tete
/// la fin du dernier bloc donné (Planner::position_float.y) ; n blocs ; dy(k) le déplacement signé en Y du k-ième bloc
/// compté depuis la tête (k = 0 : le dernier donné ; 0 pour un bloc sans mouvement). Chaque bloc est un segment droit :
/// son plus petit Y est à l'un de ses deux bouts. Le plus ancien est peut-être déjà en partie fait : son départ compte
/// quand même (la tête est entre son départ et sa fin)
template <class F>
constexpr float y_min_file(float y_tete, uint8_t n, F &&dy) {
    float y = y_tete, m = y_tete;
    for (uint8_t k = 0; k < n && m == m; ++k) { // NaN : inconnu, il le reste (decider_porte : arrêter)
        y -= dy(k);
        m = y < m || y != y ? y : m;
    }
    return m;
}

/// Poids du stylo vu par la cellule : référence bague vide, puis mesure stylo monté, chacune sur 0,5 s ; on laisse 1 s
/// au stylo pour se poser. Détecté au-dessus de 4 fois le bruit, et de 3 g au moins
inline constexpr uint16_t poids_mesure_ms = 500;
inline constexpr uint16_t poids_pose_ms = 1000;
inline constexpr uint16_t poids_affiche_ms = 1500; ///< « Stylo détecté : N g », puis le calage par le capteur
inline constexpr float poids_facteur_bruit = 4.f;
inline constexpr float poids_min_g = 3.f;
inline constexpr uint32_t poids_echantillons_min = 10; ///< moins : la cellule ne répond pas, rien n'est détecté

/// Moyenne et écart type au fil de l'eau (Welford) : aucun échantillon gardé (pile de Marlin)
struct Serie {
    uint32_t n = 0;
    double moyenne = 0;
    double m2 = 0;
    void ajouter(double x);
    float ecart_type() const;
};

struct Poids {
    bool detecte;
    float poids_g; ///< écart entre les deux mesures, en valeur absolue
    float seuil_g;
};

/// sans : bague vide ; avec : stylo monté ; echelle : grammes par unité brute de la cellule (Loadcell::GetScale)
Poids detecter(const Serie &sans, const Serie &avec, float echelle);

/// Nom d'un stylo (M2021 N) : 23 octets UTF-8 au plus, coupé entre deux caractères ; rend la longueur gardée
inline constexpr size_t nom_max = 23;
size_t couper_utf8(const char *texte, size_t longueur, size_t max = nom_max);

} // namespace od3d::stylo_math
