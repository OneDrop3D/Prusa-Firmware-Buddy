/// @file
#include "stylo_math_od3d.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace od3d::stylo_math {

namespace {

    constexpr float tolerance_mm = 0.005f; ///< nombres écrits avec 2 décimales

    bool present(float v) {
        return !std::isnan(v);
    }

    bool chevauche(const Rect &a, const Rect &b) {
        return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1;
    }

    /// Ce que couvre la forme f (autour de la buse) pendant que la buse parcourt les positions de r
    Rect balaye(const Rect &r, const Rect &f) {
        return { r.x0 + f.x0, r.y0 + f.y0, r.x1 + f.x1, r.y1 + f.y1 };
    }

    uint16_t mm_au_dessus(float v) {
        return v > 0 ? uint16_t(std::ceil(v)) : 0;
    }

} // namespace

Lecture lire(const Brut &b, Entree &out) {
    if (!present(b.v)) {
        return Lecture::non_reconnu;
    }
    if (b.v != float(version)) {
        return b.v > float(version) ? Lecture::version : Lecture::non_reconnu;
    }
    for (const float v : { b.w, b.h, b.x, b.y, b.i, b.j, b.p }) {
        if (!present(v)) {
            return Lecture::non_reconnu;
        }
    }
    if (std::abs(b.w - feuille_l) > tolerance_mm || std::abs(b.h - feuille_h) > tolerance_mm) {
        return Lecture::non_reconnu;
    }
    if (b.p != std::floor(b.p) || b.p < 1 || b.p > stylos_max || b.x > b.i || b.y > b.j) {
        return Lecture::non_reconnu;
    }
    if (b.x < marge_cote - tolerance_mm || b.y < -tolerance_mm || b.i > feuille_l - marge_cote + tolerance_mm || b.j > feuille_h + tolerance_mm) {
        return Lecture::hors_feuille;
    }
    out = { { b.x, b.y, b.i, b.j }, uint8_t(b.p) };
    return Lecture::ok;
}

Decalages decalages(Point buse_au_rond, float depassement) {
    return {
        -(buse_au_rond.x + coin_feuille.x),
        -(buse_au_rond.y + coin_feuille.y),
        z_contact - depassement - papier,
    };
}

Rect butees(const Entree &e, const Decalages &d) {
    return { e.boite.x0 - d.x, e.boite.y0 - d.y, e.boite.x1 - d.x, e.boite.y1 - d.y };
}

Atteinte atteignable(const Rect &b) {
    const Rect &a = atteinte_buse;
    return {
        mm_au_dessus(b.y1 - a.y1),
        mm_au_dessus(std::max({ a.x0 - b.x0, b.x1 - a.x1, a.y0 - b.y0 })),
    };
}

bool plausible(Point p, float marge) {
    return std::abs(p.x - buse_au_rond_nominale.x) <= marge && std::abs(p.y - buse_au_rond_nominale.y) <= marge;
}

float degagement_requis(const Rect &boite, Point decalage, Point tol) {
    // Buse aux positions du tracé (repère du rond) ; la tolérance grossit les obstacles
    const Rect buses {
        boite.x0 + coin_feuille.x - decalage.x,
        boite.y0 + coin_feuille.y - decalage.y,
        boite.x1 + coin_feuille.x - decalage.x,
        boite.y1 + coin_feuille.y - decalage.y,
    };
    const Rect sous_buse = balaye(buses, buse);
    const Rect sous_carenage = balaye(buses, carenage);
    float requis = depassement_min;
    for (const Obstacle &o : obstacles) {
        const Rect g { o.r.x0 - tol.x, o.r.y0 - tol.y, o.r.x1 + tol.x, o.r.y1 + tol.y };
        if (chevauche(sous_buse, g)) {
            requis = std::max(requis, o.h + garde);
        }
        if (chevauche(sous_carenage, g)) {
            requis = std::max(requis, o.h + garde - carenage_haut);
        }
    }
    return requis;
}

PasSuivant palper_pas(const Palpage &p, float z, float f, float f_abs, float &z_contact) {
    constexpr float e = 0.001f;
    if (std::abs(f_abs) >= p.limite) {
        return { Suite::trop_fort, z };
    }
    if (std::abs(f) >= p.but) {
        return { Suite::atteint, z };
    }
    if (std::isnan(z_contact) && std::abs(f) >= p.seuil) {
        z_contact = z;
    }
    float bas = p.z_bas;
    if (!std::isnan(z_contact)) {
        if (z <= z_contact - p.apres_contact + e) {
            return { Suite::pas_atteint, z };
        }
        bas = std::max(bas, z_contact - p.apres_contact);
    }
    if (z <= p.z_bas + e) {
        return { Suite::course, z };
    }
    const bool loin = std::isnan(z_contact) && z > p.z_fin + e;
    const float cible = loin ? std::max(z - p.pas_loin, p.z_fin) : z - fine_pas; // un pas loin ne passe pas la fenêtre
    return { Suite::descendre, std::max(bas, cible) };
}

Palpage palpage_z(float d_connu, float seuil, float pression) {
    return {
        std::max(e8_buse_z_min, d_connu - course_sous_attendu),
        d_connu + fine_dessus,
        seuil,
        pression,
        pression_course_max,
        limite_pression(pression),
        pas_approche(limite_pression(pression)),
    };
}

int16_t course_montree(float d_connu) {
    const float sous = d_connu - palpage_z(d_connu, seuil_min_g, pression_defaut_g).z_bas; // la borne même du palpage
    return sous < 1 ? 0 : int16_t(std::lround(sous));
}

Palpage palpage_premier(float seuil, float pression) {
    Palpage p = palpage_z(depassement_min, seuil, pression); // seuil, but, course après contact, limite, pas : les mêmes
    p.z_bas = e8_buse_z_min;
    p.z_fin = e8_buse_z_min; // pas de passe fine avant le contact : l'approche surveillée va jusqu'à lui
    p.vitesse_max = premier_vitesse_max; // C1
    return p;
}

Palpage palpage_feuille(float attendu, float seuil, float pression) {
    Palpage p = palpage_z(attendu, seuil, pression); // seuil, but, course après contact, limite, pas : comme la poche
    p.z_bas = std::max(e8_buse_z_min, attendu - feuille_course);
    p.z_fin = attendu + feuille_dessus;
    return p;
}

float depassement_feuille(float d_poche, float z_contact) {
    return std::abs(z_contact - (d_poche + papier)) <= feuille_ecart_max ? z_contact - papier : NAN;
}

int16_t feuille_plus_haute_mm(float d_poche, float z_contact) {
    const float ecart = z_contact - (d_poche + papier);
    return ecart > feuille_ecart_max ? int16_t(std::max(1L, std::lround(ecart))) : 0;
}

Rect zone_pointe(const Rect &boite) {
    const Point c { rond_nominal.x + coin_feuille.x, rond_nominal.y + coin_feuille.y };
    return { c.x + boite.x0 - maillage_marge, c.y + boite.y0 - maillage_marge, c.x + boite.x1 + maillage_marge, c.y + boite.y1 + maillage_marge };
}

Rect zone_mesure(const Rect &boite) {
    const Rect z = zone_pointe(boite);
    const float m = maillage_marge + plausible_mm; // la poche suit le calage X/Y, à ± 12 mm du nominal
    // T183 : tous les points de la poche, du premier au dernier (même X, Y croissant)
    const Point q0 { rond_nominal.x + point_poche(0).x, rond_nominal.y + point_poche(0).y };
    const Point q1 { rond_nominal.x + point_poche(poche_points - 1).x, rond_nominal.y + point_poche(poche_points - 1).y };
    return { std::min(z.x0, q0.x - m), std::min(z.y0, q0.y - m), std::max(z.x1, q1.x + m), std::max(z.y1, q1.y + m) };
}

Axe choisir(const std::array<float, majeurs_n> &m, float a, float b) {
    uint8_t lo = 0, hi = majeurs_n - 1;
    for (uint8_t i = 0; i < majeurs_n; ++i) {
        if (m[i] <= a) {
            lo = i;
        }
    }
    for (uint8_t i = majeurs_n; i-- > 0;) {
        if (m[i] >= b) {
            hi = i;
        }
    }
    lo = std::min<uint8_t>(lo, hi == 0 ? 0 : hi - 1); // toujours deux points au moins
    hi = std::max<uint8_t>(hi, lo + 1);
    const int pas = hi - lo;
    const int intervalles = std::clamp(int(std::ceil((m[hi] - m[lo]) / maillage_ecart_max)), 1, pas);
    Axe r { uint8_t(intervalles + 1), {} };
    for (int i = 0; i <= intervalles; ++i) {
        r.k[i] = uint8_t(lo + (i * pas + intervalles / 2) / intervalles);
    }
    return r;
}

float z_depart_z(float d) {
    return depassement_valide(d) ? d + fenetre_dessus : z_depart_e7();
}

float z_libre(float d) {
    // Relecture R2 : jamais sous le plus long stylo admis (60 mm) + 2, quelle que soit la mémoire
    return depassement_valide(d) ? std::min(z_depart_e7(), std::max(d + 20, depassement_max + 2)) : z_depart_e7();
}

float z_depart_e7() {
    return std::min(z_echange, e7_au_dessus + depassement_max);
}

void decaler_maillage(const float *source, float *dest, uint8_t nx, uint8_t ny, float pas_x, float pas_y, Point decalage) {
    const auto z = [&](int ix, int iy) {
        return source[std::clamp(ix, 0, nx - 1) * ny + std::clamp(iy, 0, ny - 1)];
    };
    for (int ix = 0; ix < nx; ++ix) {
        for (int iy = 0; iy < ny; ++iy) {
            // Position cherchée en pas de la grille, ramenée dans la grille (bords répétés)
            const float fx = std::clamp(ix + decalage.x / pas_x, 0.f, float(nx - 1));
            const float fy = std::clamp(iy + decalage.y / pas_y, 0.f, float(ny - 1));
            const int x0 = int(fx), y0 = int(fy);
            const float tx = fx - x0, ty = fy - y0;
            const float bas = z(x0, y0) + tx * (z(x0 + 1, y0) - z(x0, y0));
            const float haut = z(x0, y0 + 1) + tx * (z(x0 + 1, y0 + 1) - z(x0, y0 + 1));
            dest[ix * ny + iy] = bas + ty * (haut - bas);
        }
    }
}

uint32_t empreinte(const float *z, size_t n) {
    uint32_t h = 2166136261u; // FNV-1a sur les bits des flottants
    for (size_t i = 0; i < n; ++i) {
        uint32_t bits;
        std::memcpy(&bits, &z[i], sizeof(bits));
        h = (h ^ bits) * 16777619u;
    }
    return h;
}

float borner_appui(float total, float pas) {
    return std::clamp(total + pas, -appui_max, appui_max);
}

Point spirale(uint8_t i) {
    // Le départ, les 4 voisins, puis les 4 coins
    constexpr int8_t d[spirale_points][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 }, { 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } };
    return { d[i][0] * spirale_pas, d[i][1] * spirale_pas };
}

uint8_t FiltrePorte::lire(uint8_t brut, uint32_t ms) {
    if (brut == porte_fermee_lue) {
        if (n_fermee == 0) {
            fermee_depuis = ms;
        }
        n_fermee = n_fermee < 255 ? n_fermee + 1 : n_fermee;
        fermee_stable = n_fermee >= porte_stable_lectures && ms - fermee_depuis >= porte_stable_ms;
        etat = brut; // C6 : « fermée » tout de suite pour les protections
        candidat = inconnu;
        n = 0;
        return etat;
    }
    n_fermee = 0;
    fermee_stable = false;
    if (etat == inconnu || brut == etat) {
        etat = brut; // première lecture, ou retour à l'état retenu : le candidat est oublié
        candidat = inconnu;
        n = 0;
        return etat;
    }
    if (brut != candidat) {
        candidat = brut;
        n = 1;
        depuis = ms;
        return etat;
    }
    n = n < 255 ? n + 1 : n;
    if (n >= porte_stable_lectures && ms - depuis >= porte_stable_ms) {
        etat = brut;
        candidat = inconnu;
        n = 0;
    }
    return etat;
}

void Serie::ajouter(double x) {
    ++n;
    const double d = x - moyenne;
    moyenne += d / n;
    m2 += d * (x - moyenne);
}

float Serie::ecart_type() const {
    return n > 1 ? float(std::sqrt(m2 / (n - 1))) : 0.f;
}

Poids detecter(const Serie &sans, const Serie &avec, float echelle) {
    const float e = std::abs(echelle);
    const float poids = float(std::abs(avec.moyenne - sans.moyenne)) * e;
    const float seuil = std::max(poids_min_g, poids_facteur_bruit * std::max(sans.ecart_type(), avec.ecart_type()) * e);
    const bool assez = sans.n >= poids_echantillons_min && avec.n >= poids_echantillons_min;
    return { assez && poids >= seuil, poids, seuil };
}

size_t couper_utf8(const char *texte, size_t longueur, size_t max) {
    if (longueur <= max) {
        return longueur;
    }
    size_t n = max;
    while (n > 0 && (uint8_t(texte[n]) & 0xC0) == 0x80) {
        --n; // texte[n] continue un caractère : il part en entier
    }
    return n;
}

} // namespace od3d::stylo_math
