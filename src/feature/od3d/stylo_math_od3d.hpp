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

// ---- Cotes (mesures du 10/12, plan PLAN_2026-12-10_stylo.md §0) ----

inline constexpr float feuille_l = 148.f; ///< A5, toujours en portrait
inline constexpr float feuille_h = 210.f;
inline constexpr Point coin_feuille { 20.f, -130.f }; ///< coin bas gauche de la feuille, repère du rond
inline constexpr Point point_calage_z { 1.f, 30.f }; ///< pointe dans la poche (tôle nue), repère du rond
inline constexpr Point rond_nominal { 31.9f, 132.f }; ///< centre du rond en machine (± 2 mm)
inline constexpr Point decalage_nominal { 14.5f, -36.5f }; ///< pointe − buse, stylo plaqué au fond de la bague
/// Buse quand la pointe est au centre du rond, en nominal : (17,4 ; 168,5)
inline constexpr Point buse_au_rond_nominale { rond_nominal.x - decalage_nominal.x, rond_nominal.y - decalage_nominal.y };
inline constexpr Point echange { 205.f, 40.f }; ///< buse à l'échange des stylos
inline constexpr float z_echange = 120.f; ///< plateau à l'échange, et tant que le dépassement est inconnu
inline constexpr float survol = 14.f; ///< pointe au-dessus de la feuille pendant nos trajets (rond 11 + 3)
inline constexpr float papier = 0.10f;
inline constexpr float buse_max_c = 50.f; ///< départ refusé au-dessus (attente E2)
inline constexpr float plateau_max_c = 40.f;
inline constexpr float depassement_min = 7.f; ///< pointe sous la buse ; moins : la buse toucherait un mur de la poche
inline constexpr float depassement_max = 60.f;
inline constexpr float depassement_essai = 20.f; ///< essai à blanc : comme un stylo qui dépasse de 20 mm
inline constexpr float depassement_inconnu = 40.f; ///< hauteur de départ de E7 tant qu'aucun stylo n'a été calé
inline constexpr float e7_au_dessus = 31.f; ///< E7 : plateau à Z 31 + dépassement, pointe 20 mm au-dessus du rond
inline constexpr float e7_buse_z_min = 14.f; ///< E7 : la buse ne descend jamais plus bas
inline constexpr float e8_buse_z_min = depassement_min; ///< E8 : plus bas, c'est R7
inline constexpr float plausible_mm = 12.f; ///< R6 : écart admis à la position nominale, en X et en Y
inline constexpr float jeu_xy = 15.f; ///< E7 : la buse reste à moins de 15 mm de la position nominale
inline constexpr Rect atteinte_buse { -2.f, 35.f, 252.f, 221.f }; ///< buse jamais sous Y 35 (porte-stylo vers la porte)
inline constexpr float z_contact = 100.f; ///< Z du fichier : pointe sur la feuille
inline constexpr float z_fichier_min = 99.4f; ///< appui de 0,6 mm au plus (butée logicielle)
inline constexpr float vitesse_xy = 150.f; ///< mm/s, plafond pendant le mode
inline constexpr float vitesse_z = 20.f;
inline constexpr float acceleration = 1500.f; ///< mm/s²
inline constexpr float appui_max = 0.5f; ///< réglage fin de l'appui (phase 2)
inline constexpr uint8_t stylos_max = 8;
inline constexpr uint8_t version = 1; ///< V du contrat

/// Origine et mesure du plateau sans stylo, mises en file par M2020 : maillage de la zone de la feuille, de la poche et
/// du rond (buse en X 15 → 205, Y 0 → 190), puis la suite (M2020 S2, interne)
inline constexpr const char *gcode_mesure = "G28\nG29 P1 X15 Y0 W190 H190\nG29 P3.2\nG29 P3.13\nM2020 S2";
/// Raccourci « plusieurs feuilles », X/Y perdus : origine X/Y seule, plateau déjà baissé
inline constexpr const char *gcode_origine_xy = "G28 X Y\nM2020 S2";

/// Obstacle de la base : rectangle (repère du rond) et hauteur au-dessus de la tôle
struct Obstacle {
    Rect r;
    float h;
};
inline constexpr std::array<Obstacle, 7> obstacles { {
    { { -5.f, -5.f, 5.f, 5.f }, 11.f }, // rond Ø 10
    { { -5.f, -5.f, 15.f, 10.f }, 5.f }, // socle du rond
    { { -15.f, 10.f, 15.f, 70.f }, 5.f }, // poche du calage Z (murs de 2 mm, intérieur compté aussi)
    { { 15.f, -20.f, 19.5f, 90.f }, 5.f }, // barre gauche
    { { 15.f, 80.f, 173.f, 91.f }, 5.f }, // barre du haut
    { { 168.5f, -20.f, 173.f, 90.f }, 5.f }, // barre droite
    { { 89.1f, 90.f, 99.1f, 115.4f }, 7.f }, // patte arrière et tête de vis
} };
inline constexpr Point tolerance { 1.5f, 4.f }; ///< décalage réel − nominal, au plus (stylo de 8 à 20 mm, bague ± 0,5)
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

/// R5 : mm de la boîte que la buse n'atteint pas (arrondis au mm supérieur) ; haut : au-delà du fond (Y), ailleurs : sur
/// les autres côtés
struct Atteinte {
    uint16_t haut = 0;
    uint16_t ailleurs = 0;
    bool ok() const { return haut == 0 && ailleurs == 0; }
};
Atteinte atteignable(const Rect &butees_buse);

/// R6 : la buse du calage X/Y est-elle là où le rond doit être, à plausible_mm près
bool plausible(Point buse_au_rond);

/// Dépassement minimal pour que ni la buse ni le carénage n'approchent à moins de 2 mm un obstacle de la base pendant le
/// tracé de la boîte (repère du fichier), tolérance du décalage comprise ; jamais moins que depassement_min
float degagement_requis(const Rect &boite);

/// Hauteur de la buse au début de E7 et E8 : pointe ~20 mm au-dessus du rond (dépassement mémorisé, 0 : inconnu)
float z_depart_e7(float depassement_memorise);

/// Maillage z[ix * ny + iy] (ix vers X, pas pas_x) recopié de source dans dest (tableaux distincts) avec
/// dest(p) = source(p + decalage) : interpolation bilinéaire, bords répétés. Nivellement à la buse, correction lue sous
/// la pointe du stylo
void decaler_maillage(const float *source, float *dest, uint8_t nx, uint8_t ny, float pas_x, float pas_y, Point decalage);

/// Empreinte d'un maillage : le maillage décalé de la séance stylo est-il encore celui de Marlin ?
uint32_t empreinte(const float *z, size_t n);

/// Réglage fin de l'appui (phase 2) : total après un pas, borné à ± appui_max
float borner_appui(float total, float pas);

} // namespace od3d::stylo_math
