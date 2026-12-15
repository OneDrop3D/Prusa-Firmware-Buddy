// OneDrop3D : mode stylo, calculs purs (doc/od3d/STYLO.md) : refus de M2020, conversions feuille ↔ machine, atteinte,
// zones interdites selon le dépassement, maillage décalé.
#include <feature/od3d/stylo_math_od3d.hpp>

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <tuple>
#include <vector>

using namespace od3d::stylo_math;
using Catch::Matchers::WithinAbs;

namespace {

constexpr float absent = std::numeric_limits<float>::quiet_NaN();

/// Exemple complet du contrat (doc/od3d/STYLO.md §1.6), fichier de référence des tests de PrintForge
constexpr const char *exemple = "; od3d-stylo 1\n"
                                "M862.3 P \"COREONE\"\n"
                                "M862.6 P\"OD3D Stylo\"\n"
                                "M2020 V1 W148.00 H210.00 X40.00 Y60.00 I100.00 J120.00 P2\n"
                                "M73 P0 R1\n"
                                "M2021 S1 P2 N\"Noir\" C\"000000\" X40.00 Y60.00\n";

/// Paramètres de la ligne M2020 d'un fichier
Brut ligne_m2020(const char *texte) {
    Brut b { absent, absent, absent, absent, absent, absent, absent, absent };
    const char *l = std::strstr(texte, "M2020 ");
    REQUIRE(l != nullptr);
    for (const char *c = l + 6; *c && *c != '\n'; ++c) {
        if (c[-1] != ' ') {
            continue;
        }
        float v;
        if (std::sscanf(c + 1, "%f", &v) != 1) {
            continue;
        }
        switch (*c) {
        case 'V': b.v = v; break;
        case 'W': b.w = v; break;
        case 'H': b.h = v; break;
        case 'X': b.x = v; break;
        case 'Y': b.y = v; break;
        case 'I': b.i = v; break;
        case 'J': b.j = v; break;
        case 'P': b.p = v; break;
        }
    }
    return b;
}

Brut valide() {
    return { 1, 148, 210, 40, 60, 100, 120, 2 };
}

Lecture lu(const Brut &b) {
    Entree e {};
    return lire(b, e);
}

} // namespace

TEST_CASE("stylo : M2020 de l'exemple du contrat") {
    Entree e {};
    REQUIRE(lire(ligne_m2020(exemple), e) == Lecture::ok);
    CHECK(e.stylos == 2);
    CHECK(e.boite.x0 == 40);
    CHECK(e.boite.y0 == 60);
    CHECK(e.boite.x1 == 100);
    CHECK(e.boite.y1 == 120);
}

TEST_CASE("stylo : refus de M2020") {
    Brut b = valide();
    b.v = 2;
    CHECK(lu(b) == Lecture::version); // R2
    b.v = 0;
    CHECK(lu(b) == Lecture::non_reconnu);
    b = valide();
    b.v = absent;
    CHECK(lu(b) == Lecture::non_reconnu);

    // R3 : feuille A4, nombre de stylos, paramètre absent
    b = valide();
    b.w = 210, b.h = 297;
    CHECK(lu(b) == Lecture::non_reconnu);
    for (const float p : { 0.f, 9.f, 2.5f, absent }) {
        b = valide();
        b.p = p;
        CHECK(lu(b) == Lecture::non_reconnu);
    }
    b = valide();
    b.p = 8;
    CHECK(lu(b) == Lecture::ok);
    b = valide();
    b.j = absent;
    CHECK(lu(b) == Lecture::non_reconnu);
    b = valide();
    b.x = 120; // boîte à l'envers
    CHECK(lu(b) == Lecture::non_reconnu);

    // R4 : hors de la feuille, bords compris
    b = valide();
    b.i = 148.5f;
    CHECK(lu(b) == Lecture::hors_feuille);
    b = valide();
    b.y = -1;
    CHECK(lu(b) == Lecture::hors_feuille);
    // STY-11 : 5 mm de chaque côté, les barres du cadre sont là
    b = { 1, 148, 210, 5, 0, 143, 210, 1 };
    CHECK(lu(b) == Lecture::ok);
    b.x = 4.9f;
    CHECK(lu(b) == Lecture::hors_feuille);
    b.x = 5, b.i = 143.1f;
    CHECK(lu(b) == Lecture::hors_feuille);
}

TEST_CASE("stylo : feuille -> machine -> feuille") {
    const Decalages d = decalages(buse_au_rond_nominale, 20.f);
    // Coin bas gauche de la feuille, sur le papier : la buse en (40,25 ; 31,9) (T182 : (38,6 ; 38,9) avec l'ancienne pièce),
    // 20,1 mm au-dessus de la tôle ; la pointe (buse + décalage nominal) en (52,4 ; 2,0), le coin mesuré dans la CAO (le
    // porte-stylo ne change pas la feuille)
    const Entree coin { { 0, 0, 0, 0 }, 1 };
    const Rect b = butees(coin, d);
    CHECK_THAT(b.x0, WithinAbs(40.25, 1e-4));
    CHECK_THAT(b.y0, WithinAbs(31.9, 1e-4));
    CHECK_THAT(z_natif(d, z_contact), WithinAbs(20.1, 1e-4));
    CHECK_THAT(b.x0 + decalage_nominal.x, WithinAbs(52.4, 1e-4));
    CHECK_THAT(b.y0 + decalage_nominal.y, WithinAbs(2.0, 1e-4));
    CHECK_THAT(z_natif(d, z_fichier_min), WithinAbs(19.5, 1e-4)); // appui de 0,6 mm au plus

    // Aller-retour : logique = natif + décalage
    const Entree point { { 40, 60, 40, 60 }, 1 };
    const Rect n = butees(point, d);
    CHECK_THAT(n.x0 + d.x, WithinAbs(40, 1e-4));
    CHECK_THAT(n.y0 + d.y, WithinAbs(60, 1e-4));
    CHECK_THAT(z_natif(d, 102.f) + d.z, WithinAbs(102, 1e-4));
}

TEST_CASE("stylo : quatre coins de la feuille, atteinte de la buse") {
    const Decalages d = decalages(buse_au_rond_nominale, 20.f);
    const auto atteinte = [&](float x, float y) {
        return atteignable(butees({ { x, y, x, y }, 1 }, d));
    };
    // T182 : la pointe de la nouvelle pièce est 7 mm moins devant la buse : la feuille atteinte glisse de 7 mm vers le haut.
    // C3 : « buse jamais sous Y » a suivi (28 au lieu de 35) : le bas de la feuille (buse en Y 31,9) est atteint
    CHECK(atteinte(0, 0).ok());
    CHECK(atteinte(148, 0).ok());
    CHECK(atteinte(0, 210).haut == 21); // buse en Y 241,9 : le haut de la feuille est hors d'atteinte
    CHECK(atteinte(148, 210).haut == 21);
    CHECK(atteinte(148, 210).ailleurs == 0);

    // Zone utile avec une marge du haut de 35 mm (PrintForge en met 40) : atteinte en nominal ; 189,1 au plus (182,1 avant)
    CHECK(atteignable(butees({ { 6, 6, 142, 175 }, 1 }, d)).ok());
    CHECK(atteinte(0, 189).ok());
    CHECK(atteinte(0, 189.5f).haut == 1);
    // Stylo de Ø 20 (axe 3 mm plus devant que le nominal) et base posée 2 mm plus au fond : 184,1 au plus
    const Decalages gros = decalages({ buse_au_rond_nominale.x, buse_au_rond_nominale.y + 3 + 2 }, 20.f);
    CHECK(atteignable(butees({ { 6, 6, 142, 184 }, 1 }, gros)).ok());
    CHECK(atteignable(butees({ { 6, 6, 142, 185 }, 1 }, gros)).haut == 1);

    // Rond calé 12 mm plus près de la porte : le bas de la feuille passe sous Y 28
    const Decalages devant = decalages({ buse_au_rond_nominale.x, buse_au_rond_nominale.y - 12 }, 20.f);
    const Atteinte a = atteignable(butees({ { 6, 6, 142, 175 }, 1 }, devant));
    CHECK(a.haut == 0);
    CHECK(a.ailleurs == 3); // 28 − 25,9

    // C3, banc du relecteur (bornes.cpp) : la zone conseillée de PrintForge (X 6 → 142, Y 6 → 170) est atteinte pour tout
    // stylo de Ø 8 à 20 (plaqué au fond de la bague : axe à −29,9 + (14 − Ø) / 2) et la base posée à ± 2 mm en Y ; avec
    // Y 35, un Ø 8 ou un Ø 10 la refusait dès 1 à 2 mm (« Le dessin est à 1 mm hors d'atteinte »)
    for (const float diametre : { 8.f, 10.f, 14.f, 20.f }) {
        for (const float base : { -2.f, 0.f, 2.f }) {
            CAPTURE(diametre, base);
            const float dy = decalage_nominal.y + (14 - diametre) / 2;
            const Decalages s = decalages({ rond_nominal.x - decalage_nominal.x, rond_nominal.y + base - dy }, 20.f);
            CHECK(atteignable(butees({ { 6, 6, 142, 170 }, 1 }, s)).ok());
        }
    }
}

TEST_CASE("stylo : rond à sa place (R6)") {
    CHECK(plausible(buse_au_rond_nominale));
    CHECK(plausible({ buse_au_rond_nominale.x + 12, buse_au_rond_nominale.y - 12 }));
    CHECK_FALSE(plausible({ buse_au_rond_nominale.x + 12.1f, buse_au_rond_nominale.y }));
    CHECK_FALSE(plausible({ buse_au_rond_nominale.x, buse_au_rond_nominale.y - 12.1f }));
    // R5 (relecture du lot 52) : un centre confirmé par l'utilisateur, jusqu'à 25 mm (une future pièce)
    CHECK(plausible({ buse_au_rond_nominale.x + 20, buse_au_rond_nominale.y - 25 }, plausible_aide_mm));
    CHECK_FALSE(plausible({ buse_au_rond_nominale.x + 25.1f, buse_au_rond_nominale.y }, plausible_aide_mm));
    CHECK_FALSE(plausible({ buse_au_rond_nominale.x + 20, buse_au_rond_nominale.y })); // le capteur seul : toujours 12 mm
}

TEST_CASE("stylo : zones interdites selon le dépassement") {
    // Loin de tout obstacle haut : le minimum
    CHECK(degagement_requis({ 30, 130, 140, 170 }) == depassement_min);
    CHECK(degagement_requis({ 19.6f, 60, 100, 100 }) == depassement_min);

    // Carénage au-dessus du rond (x < 19,55, y 53,9 → 119,9 ; T182 : x < 21,2, y 46,9 → 112,9 avec l'ancienne pièce) :
    // 11 + 2 − 2,78
    CHECK_THAT(degagement_requis({ 19.5f, 60, 100, 100 }), WithinAbs(10.22, 1e-4));
    CHECK_THAT(degagement_requis({ 6, 6, 142, 175 }), WithinAbs(10.22, 1e-4)); // toute la zone utile
    CHECK(degagement_requis({ 10, 120, 20, 127 }) == depassement_min);
    CHECK_THAT(degagement_requis({ 10, 119.8f, 20, 127 }), WithinAbs(10.22, 1e-4));

    // Buse au-dessus du rond (x < 2,15, y 81,1 → 109,1 ; avant : x < 3,8, y 74,1 → 102,1) : 11 + 2
    CHECK_THAT(degagement_requis({ 2.05f, 87.6f, 10, 113 }), WithinAbs(13, 1e-4));
    CHECK_THAT(degagement_requis({ 2.25f, 87.6f, 10, 113 }), WithinAbs(10.22, 1e-4));
    CHECK_THAT(degagement_requis({ 0, 109, 4.9f, 113 }), WithinAbs(13, 1e-4));
    CHECK_THAT(degagement_requis({ 0, 109.2f, 4.9f, 113 }), WithinAbs(10.22, 1e-4));

    // Base du 11/12 au soir : plus de patte ni de vis au fond ; les barres (5 mm) ne demandent que le minimum
    CHECK(degagement_requis({ 80, 176, 90, 180 }) == depassement_min);
    CHECK(degagement_requis({ 5, 150, 143, 210 }) == depassement_min);
}

TEST_CASE("stylo STY-07 : zones interdites, décalage lu au calage X/Y") {
    // Le calage dit où est le stylo : il ne reste que la pose de la base (± 2), le dépassement requis baisse
    CHECK_THAT(decalage_cale(buse_au_rond_nominale).x, WithinAbs(decalage_nominal.x, 1e-4));
    CHECK_THAT(decalage_cale(buse_au_rond_nominale).y, WithinAbs(decalage_nominal.y, 1e-4));
    const Rect pres_du_rond { 19.5f, 60, 100, 100 };
    CHECK_THAT(degagement_requis(pres_du_rond), WithinAbs(10.22, 1e-4));
    CHECK(degagement_requis({ 23, 60, 100, 100 }, decalage_cale(buse_au_rond_nominale), tolerance_calee) == depassement_min);
    // Stylo de Ø 20 : 3 mm plus devant que le nominal ; la tolérance calée le suit
    const Point gros { buse_au_rond_nominale.x, buse_au_rond_nominale.y + 3 };
    CHECK_THAT(degagement_requis({ 10, 113.8f, 20, 120 }, decalage_cale(gros), tolerance_calee), WithinAbs(10.22, 1e-4));
    CHECK(degagement_requis({ 10, 114, 20, 120 }, decalage_cale(gros), tolerance_calee) == depassement_min);
}

TEST_CASE("stylo STY-01 : contact dans les deux sens, test du doigt") {
    CHECK_FALSE(contact(29.9f, 30));
    CHECK(contact(30, 30));
    CHECK(contact(-30, 30)); // cellule lue à l'envers : le contact arrête quand même
    CHECK_FALSE(contact(-29.9f, 30));
    CHECK(contact(250, 500)); // arrêt de sûreté à 250 g, quel que soit le seuil
    CHECK(contact(-250, 500));
    CHECK_FALSE(contact(-249, 500));
    CHECK(contact(-80, 80)); // essai du 11/12 : −80 g, la bonne pression

    // C1 : le test du doigt demande le plus grand de 2 × seuil et de la moitié de la pression visée
    CHECK(doigt_poussee(30, 80) == 60);
    CHECK(doigt_poussee(5, 80) == 40); // seuil bas (cellule calme) : la moitié de la pression, plus 10 g
    CHECK(doigt_poussee(5, 10) == 10);
    // T181, C1 (relecture du lot 52) : le test lu toutes les 6 ms (deux échantillons frais et un tour d'idle()), comme
    // sur la machine ; force(ms) donne la force depuis le zéro ; la fin : l'heure de la réussite ou de la reprise (-1 : ni
    // l'une ni l'autre), et le plus grand écart du repos à zéro
    struct FinDoigt {
        int32_t reussi = -1, reprise = -1;
        float repos_max = 0;
        bool pousse = false;
    };
    const auto jouer_doigt = [](auto force, uint32_t fin_ms, float seuil = 5, float pression = 80) {
        TestDoigt t;
        FinDoigt r;
        for (uint32_t ms = 0; ms < fin_ms; ms += 6) {
            const Doigt d = t.lire(force(ms), seuil, pression, ms + 1000);
            r.repos_max = std::max(r.repos_max, std::abs(t.repos));
            r.pousse = t.pousse;
            if (d == Doigt::reussi) {
                r.reussi = int32_t(ms);
                break;
            }
            if (d == Doigt::reprendre) {
                r.reprise = int32_t(ms);
                break;
            }
        }
        return r;
    };
    // Bruit de la cellule : uniforme, écart-type 1 g (déterministe : le même partout)
    uint32_t graine = 12345;
    const auto bruit = [&graine](float sigma) {
        graine = graine * 1664525u + 1013904223u;
        return sigma * 1.7320508f * (2 * float(graine >> 8) / 16777216.f - 1);
    };
    for (const float signe : { -1.f, 1.f }) {
        CAPTURE(signe);
        // Une poussée trop faible ne compte pas ; une poussée nette, dans un sens ou dans l'autre, puis le relâchement
        TestDoigt t;
        CHECK(t.lire(signe * 50, 5, 80, 0) == Doigt::attendre); // avant le repos (0,3 s calmes) : aucune poussée comptée
        CHECK_FALSE(t.pousse);
        CHECK(t.lire(0, 5, 80, 6) == Doigt::attendre);
        CHECK(t.lire(0, 5, 80, 6 + doigt_calme_ms) == Doigt::attendre); // repos connu : 0 g
        CHECK(t.connu);
        CHECK(t.lire(signe * 12, 5, 80, 400) == Doigt::attendre); // 12 g : le contact, pas une poussée
        CHECK_FALSE(t.pousse);
        // C2 : la poussée tenue 100 ms, toutes les lectures au-delà de 40 g, du même côté
        CHECK(t.lire(signe * 40, 5, 80, 406) == Doigt::attendre);
        CHECK(t.lire(signe * 45, 5, 80, 406 + doigt_tenue_ms - 1) == Doigt::attendre);
        CHECK_FALSE(t.pousse);
        CHECK(t.lire(signe * 45, 5, 80, 406 + doigt_tenue_ms) == Doigt::attendre);
        CHECK(t.pousse);

        // C2, banc du relecteur : un seul choc (porte claquée, table heurtée), une lecture de 45 g : rien ; de même 11 g pour
        // 20 g visés (poussée de 10 g). Avant C2 : réussi 0,3 s après
        const FinDoigt choc = jouer_doigt([&](uint32_t ms) { return (ms >= 1500 && ms < 1506 ? signe * 45 : 0.f) + bruit(1); }, 6000);
        CHECK_FALSE(choc.pousse);
        CHECK(choc.reussi == -1);
        CHECK(choc.reprise == -1);
        const FinDoigt choc_fin = jouer_doigt([&](uint32_t ms) { return (ms >= 1500 && ms < 1506 ? signe * 11 : 0.f) + bruit(0.5f); }, 6000, 5, 20);
        CHECK_FALSE(choc_fin.pousse);
        CHECK(choc_fin.reussi == -1);
        // Un à-coup de 90 ms ne compte pas ; 120 ms, si
        const FinDoigt court = jouer_doigt([&](uint32_t ms) { return ms >= 1500 && ms < 1590 ? signe * 60 : 0.f; }, 4000);
        CHECK_FALSE(court.pousse);
        const FinDoigt assez = jouer_doigt([&](uint32_t ms) { return ms >= 1500 && ms < 1620 ? signe * 60 : 0.f; }, 4000);
        CHECK(assez.reussi >= 1620 + int32_t(doigt_calme_ms));
        // Un choc qui sonne (± 60 g d'une lecture à l'autre pendant 0,3 s) : jamais du même côté 100 ms, rien
        const FinDoigt sonne = jouer_doigt([&](uint32_t ms) { return ms >= 1500 && ms < 1800 ? ((ms / 6) % 2 ? 60.f : -60.f) : 0.f; }, 4000);
        CHECK_FALSE(sonne.pousse);

        // Référence : poussée rapide (60 g en 0,3 s), tenue 1 s, lâchée : réussi 0,3 s après le relâchement
        const FinDoigt rapide = jouer_doigt([&](uint32_t ms) {
            const float g = ms < 1000 ? 0.f : ms < 1300 ? 60.f * float(ms - 1000) / 300 : ms < 2300 ? 60.f : 0.f;
            return signe * g + bruit(1);
        }, 6000);
        CHECK(rapide.reussi >= 2300 + int32_t(doigt_calme_ms));
        CHECK(rapide.reussi <= 2300 + int32_t(doigt_calme_ms) + 30);

        // C1 : poussée lente (20 g/s, en regardant le chiffre) : le repos ne la suit pas (avant : il la suivait, aucune
        // poussée n'était comptée, le lâcher comptait comme une poussée, « Lâchez » sans fin). La poussée est vue vers 3,04 s
        // (40 g au-dessus du repos) ; tenue jusqu'à 5 s puis lâchée en 0,1 s : réussi après le relâchement
        const auto lente = [&](uint32_t lache, uint32_t ms) {
            const float g = ms < 1000 ? 0.f : ms < 4000 ? 60.f * float(ms - 1000) / 3000 : ms < lache ? 60.f
                : ms < lache + 100                      ? 60.f * (1 - float(ms - lache) / 100)
                                                        : 0.f;
            return signe * g + bruit(1);
        };
        const FinDoigt l = jouer_doigt([&](uint32_t ms) { return lente(5000, ms); }, 20000);
        CHECK(l.reussi >= 5100 + int32_t(doigt_calme_ms) - 60);
        CHECK(l.reussi <= 5100 + int32_t(doigt_calme_ms) + 30);
        CHECK(l.repos_max <= 8); // jamais plus de 2 g/s pendant la poussée
        // Le banc du relecteur (tenue jusqu'à 6 s, soit 3 s après la poussée vue) : le test reprend depuis « Ne touchez pas
        // le stylo » au lieu d'attendre sans fin
        const FinDoigt l6 = jouer_doigt([&](uint32_t ms) { return lente(6000, ms); }, 20000);
        CHECK(l6.reussi == -1);
        CHECK(l6.reprise >= 3000 + int32_t(doigt_lacher_ms));
        CHECK(l6.reprise <= 3300 + int32_t(doigt_lacher_ms));
        // Tenue 1 s, lâchée, puis l'utilisateur repousse à 55 g et tient : la réussite vient du premier relâchement, pas du
        // second appui (avant : réussite à 55 g, doigt posé, et la tête partait)
        const FinDoigt l2 = jouer_doigt([&](uint32_t ms) {
            return ms < 9000 ? lente(5000, ms) : signe * (ms < 9300 ? 55.f * float(ms - 9000) / 300 : 55.f) + bruit(1);
        }, 20000);
        CHECK(l2.reussi >= 0);
        CHECK(l2.reussi < 9000);
        // Rampes de 25 à 60 g/s jusqu'à 80 g, tenues 0,5 s, lâchées : réussi après le relâchement
        for (const float vit : { 25.f, 33.f, 40.f, 60.f }) {
            CAPTURE(vit);
            const uint32_t fin_rampe = 1000 + uint32_t(80 / vit * 1000), lache = fin_rampe + 500;
            const FinDoigt rr = jouer_doigt([&](uint32_t ms) {
                const float g = ms < 1000 ? 0.f : ms < fin_rampe ? vit * float(ms - 1000) / 1000 : ms < lache ? 80.f : 0.f;
                return signe * g + bruit(1);
            }, 12000);
            CHECK(rr.reussi >= int32_t(lache));
            CHECK(rr.reussi <= int32_t(lache + doigt_calme_ms) + 30);
        }

        // La pointe garde 12 g après la poussée (le stylo ou la pièce imprimée) : réussi 0,3 s après le relâchement (avant
        // T181, sous le seuil de 5 g exigé : jamais)
        const FinDoigt residu = jouer_doigt([&](uint32_t ms) { return ms < 500 ? 0.f : ms < 900 ? signe * 150 : signe * 12; }, 3000);
        CHECK(residu.reussi >= 900 + int32_t(doigt_calme_ms));
        CHECK(residu.reussi <= 900 + int32_t(doigt_calme_ms) + 12);
        // Un reste de la moitié de la poussée ou plus : pas relâché ; au bout de 3 s, le test reprend (C1)
        const FinDoigt reste = jouer_doigt([&](uint32_t ms) { return ms < 500 ? 0.f : ms < 900 ? signe * 150 : signe * 20; }, 6000);
        CHECK(reste.reussi == -1);
        CHECK(reste.reprise >= 500 + int32_t(doigt_lacher_ms));
        CHECK(reste.reprise <= 500 + int32_t(doigt_lacher_ms) + 120);

        // Le doigt reste posé après la poussée, la force tremble (pièce raide, 2000 g/mm) : jamais calme, jamais réussi ;
        // le test reprend
        const FinDoigt pose = jouer_doigt([&](uint32_t ms) {
            return ms < 500 ? 0.f : ms < 900 ? signe * 150 : signe * (10 + 15 * float((ms / 18) % 2));
        }, 6000);
        CHECK(pose.reussi == -1);
        CHECK(pose.reprise >= 0);
        // R1 (relecture du lot 52), limite connue et dite dans STYLO.md : un doigt resté posé à 15 g sans trembler (1 g) passe
        // (moins que la moitié de la poussée) ; un relâchement sous un quart de la poussée bloquerait le reste de 12 g plus haut
        const FinDoigt leger = jouer_doigt([&](uint32_t ms) { return (ms < 1000 ? 0.f : ms < 1500 ? signe * 60 : signe * 15) + bruit(1); }, 6000);
        CHECK(leger.reussi >= 1500 + int32_t(doigt_calme_ms));
        // Une poussée tenue sans bouger (impossible à la main) : calme, mais loin du repos : jamais réussi, reprise
        const FinDoigt tenue = jouer_doigt([&](uint32_t ms) { return ms < 500 ? 0.f : signe * 60; }, 6000);
        CHECK(tenue.reussi == -1);
        CHECK(tenue.reprise >= 500 + int32_t(doigt_lacher_ms));

        // La cellule dérive (buse qui refroidit, 10 g en 2 s) avant la poussée : pas de fausse poussée ; le repos la suit
        // lentement ; la vraie poussée et son relâchement se comptent depuis lui
        const FinDoigt derive = jouer_doigt([&](uint32_t ms) {
            const float d = signe * 0.005f * float(ms);
            return ms < 2000 ? d : ms < 2400 ? d + signe * 60 : d;
        }, 5000);
        CHECK(derive.reussi >= 2400 + int32_t(doigt_calme_ms));
        CHECK(derive.reussi <= 2400 + int32_t(doigt_calme_ms) + 12);
        // Zéro pris doigt posé (50 g, plus que la poussée demandée) : lâché avant la première fenêtre calme, la force est à
        // 50 g de l'autre côté et y reste ; le repos s'y met, puis la vraie poussée et son relâchement
        const FinDoigt zero_faux = jouer_doigt([&](uint32_t ms) {
            return ms < 1000 ? -signe * 50 : ms < 1400 ? -signe * 50 + signe * 60 : -signe * 50;
        }, 5000);
        CHECK(zero_faux.reussi >= 1400 + int32_t(doigt_calme_ms));
        CHECK(zero_faux.reussi <= 1400 + int32_t(doigt_calme_ms) + 12);
        // Zéro pris doigt posé, lâché 0,5 s après (le repos était déjà pris à 0), puis rien : une « poussée » sans
        // relâchement ; le test reprend au bout de 3 s, avec un zéro neuf (C1 ; avant : « Lâchez » sans fin)
        const FinDoigt zero_lache = jouer_doigt([&](uint32_t ms) { return (ms < 500 ? 0.f : -signe * 50) + bruit(1); }, 8000);
        CHECK(zero_lache.reussi == -1);
        CHECK(zero_lache.reprise >= 500 + int32_t(doigt_lacher_ms));
        CHECK(zero_lache.reprise <= 500 + int32_t(doigt_lacher_ms) + 120);
        // Une force qui traverse zéro (poussée sur la buse avec un zéro faussé) ne suffit plus : un passage n'est pas un
        // relâchement
        const FinDoigt traverse = jouer_doigt([&](uint32_t ms) {
            return ms < 300 ? 0.f : ms < 600 ? signe * 60 : signe * (60 - 0.4f * float(ms - 600));
        }, 1200);
        CHECK(traverse.reussi == -1);
    }
    // Pointe fine (20 g) : poussée de 10 g ; bruit de la cellule (± 3 g, seuil 5 g) : calme quand même
    const FinDoigt fine = jouer_doigt([](uint32_t ms) {
        const float n = 3 * std::sin(float(ms) * 1.7f);
        return n + (ms >= 600 && ms < 900 ? 14.f : 0.f);
    }, 3000, 5, 20);
    CHECK(fine.reussi >= 900 + int32_t(doigt_calme_ms));
    CHECK(fine.reussi <= 900 + int32_t(doigt_calme_ms) + 12);
    // C1, banc du relecteur (doigt2) : seuil 5 et 9 g (bruit σ = seuil / 3), rampes de 20 à 120 g/s jusqu'à 80 g, tenues
    // 0,5 s, lâchées : toujours réussi (avant : bloqué sur « Lâchez la pointe » sous 45 g/s)
    for (const float seuil : { 5.f, 9.f }) {
        for (const float vit : { 20.f, 30.f, 45.f, 70.f, 120.f }) {
            CAPTURE(seuil, vit);
            const uint32_t fin_rampe = 1000 + uint32_t(80 / vit * 1000), lache = fin_rampe + 500;
            const FinDoigt rr = jouer_doigt([&](uint32_t ms) {
                const float g = ms < 1000 ? 0.f : ms < fin_rampe ? vit * float(ms - 1000) / 1000 : ms < lache ? 80.f : 0.f;
                return -g + bruit(seuil / 3 / 1.4142f);
            }, 8000, seuil, 80);
            CHECK(rr.reussi >= int32_t(lache));
            CHECK(rr.reussi <= int32_t(lache + doigt_calme_ms) + 60);
        }
    }
}

TEST_CASE("stylo §4 : pression visée, M2021 Q") {
    CHECK(pression_visee(-1, pression_defaut_g) == 80); // fichier sans Q : le réglage
    CHECK(pression_visee(-1, 150) == 150);
    CHECK(pression_visee(120, 80) == 120); // Q du fichier
    CHECK(pression_visee(0, 80) == 10); // toujours dans 10 à 200 g
    CHECK(pression_visee(5000, 80) == 200);
    CHECK(pression_visee(-1, 0) == 10);
    CHECK(pression_visee(-1, 255) == 200);
    CHECK(pression_max_g < force_max_g); // la pression visée s'arrête toujours avant l'arrêt de sûreté
}

namespace {
// Points majeurs du maillage de la CORE One (Configuration_COREONE*.h : X_BED_SIZE 250, Y_BED_SIZE 220, grille 21,
// bord 1, pas majeur 3 ; MESH_MIN_X = -(250 / 18) + 15 = 2 en entiers, MESH_MIN_Y = 3) ; stylo_od3d.cpp vérifie X à la
// compilation
std::array<float, majeurs_n> majeurs(float min, float max) {
    std::array<float, majeurs_n> m {};
    for (uint8_t k = 0; k < majeurs_n; ++k) {
        m[k] = min + (1 + 3 * k) * (max - min) / 20;
    }
    return m;
}
const std::array<float, majeurs_n> mx = majeurs(2, 248); // 14,3 51,2 88,1 125 161,9 198,8 235,7
const std::array<float, majeurs_n> my = majeurs(3, 217); // 13,7 45,8 77,9 110 142,1 174,2 206,3

/// La grille d'une boîte : nombre de points, et chaque côté de la zone de la pointe encadré (ou au bout du plateau)
size_t grille(const Rect &boite) {
    const Rect z = zone_pointe(boite);
    const Axe ax = choisir(mx, z.x0, z.x1), ay = choisir(my, z.y0, z.y1);
    for (const auto &[axe, m, a, b] : { std::tuple { ax, mx, z.x0, z.x1 }, std::tuple { ay, my, z.y0, z.y1 } }) {
        CHECK(axe.n >= 2);
        CHECK((m[axe.k[0]] <= a || axe.k[0] == 0));
        CHECK((m[axe.k[axe.n - 1]] >= b || axe.k[axe.n - 1] == majeurs_n - 1));
        for (uint8_t i = 1; i < axe.n; ++i) {
            CHECK(axe.k[i] > axe.k[i - 1]);
            CHECK(m[axe.k[i]] - m[axe.k[i - 1]] <= maillage_ecart_max);
        }
    }
    return size_t(ax.n) * ay.n;
}
} // namespace

TEST_CASE("stylo : mesure du plateau, là où la pointe va, grille grossière") {
    // La zone de la pointe : la boîte sur la feuille (coin en (52,4 ; 2,0) au rond nominal), ± 3
    const Rect z = zone_pointe({ 5, 0, 143, 210 });
    CHECK_THAT(z.x0, WithinAbs(54.4, 1e-4));
    CHECK_THAT(z.y1, WithinAbs(215, 1e-4));

    // Feuille entière (X 5 → 143) : 3 × 3 ; avant, 5 × 6 = 30 points (X 15 → 205, Y 0 → 190)
    CHECK(grille({ 5, 0, 143, 210 }) == 9);
    const Rect zf = zone_pointe({ 5, 0, 143, 210 });
    const Axe fx = choisir(mx, zf.x0, zf.x1);
    CHECK((fx.k[0] == 1 && fx.k[1] == 3 && fx.k[2] == 5)); // X 51,2 125 198,8
    const Axe fy = choisir(my, zf.y0, zf.y1);
    CHECK((fy.k[0] == 0 && fy.k[1] == 3 && fy.k[2] == 6)); // Y 13,7 110 206,3

    // Petits dessins (60 mm de côté) partout sur la feuille : 4 points
    for (float x = 5; x <= 83; x += 6) {
        for (float y = 0; y <= 150; y += 6) {
            CAPTURE(x, y);
            CHECK(grille({ x, y, x + 60, y + 60 }) == 4);
        }
    }
    // Zone utile de PrintForge, et des boîtes plus grandes : jamais plus de 9
    CHECK(grille({ 6, 6, 142, 170 }) <= 9);
    for (float w = 10; w <= 138; w += 8) {
        CHECK(grille({ 5, 0, 5 + w, 210 }) <= 9);
        CHECK(grille({ 5, 0, 5 + w, w }) <= 9);
    }
    // Une boîte d'un point : deux points par axe quand même
    CHECK(grille({ 74, 105, 74, 105 }) == 4);

    // Relecture D-E : la zone mesurée comprend la poche du calage Z (X 32,9, Y 157 au rond nominal)
    const Rect zm = zone_mesure({ 40, 40, 100, 100 });
    CHECK(zm.x0 <= 32.9f - maillage_marge);
    CHECK(zm.y1 >= 157 + maillage_marge);
    CHECK(contient(zm, zone_pointe({ 40, 40, 100, 100 })));
    const Axe ax = choisir(mx, zm.x0, zm.x1), ay = choisir(my, zm.y0, zm.y1);
    CHECK(ax.n * ay.n <= 9);
    const Rect zt = zone_mesure({ 5, 0, 143, 210 });
    CHECK(choisir(mx, zt.x0, zt.x1).n * choisir(my, zt.y0, zt.y1).n == 9);

    // Raccourci « plusieurs feuilles » : seulement si la nouvelle zone est dans celle qui a été mesurée
    CHECK(contient(zone_pointe({ 5, 0, 143, 210 }), zone_pointe({ 6, 6, 142, 170 })));
    CHECK_FALSE(contient(zone_pointe({ 40, 40, 100, 100 }), zone_pointe({ 40, 40, 101, 100 })));
}

TEST_CASE("stylo : trait parasite du 11/12, la pointe toujours levée avant un X/Y") {
    // Pour tous les dépassements admis et tous les calages du rond, M2021 laisse la pointe à 14 mm au-dessus de la
    // feuille ; le premier G0 du fichier (sans Z) part de là : plus haut que toute levée permise
    for (float dep = depassement_min; dep <= depassement_max; dep += 0.5f) {
        for (const Point rond : { buse_au_rond_nominale, Point { buse_au_rond_nominale.x + plausible_mm, buse_au_rond_nominale.y - plausible_mm } }) {
            const Decalages d = decalages(rond, dep);
            CHECK_THAT(pointe_au_dessus(d, z_pose(d)), WithinAbs(survol, 1e-3));
            CHECK(pointe_au_dessus(d, z_pose(d)) >= levee_max);
            // Pointe sur la feuille (Z du fichier 100) : 0 ; levée de 2 mm (Z 102) : 2
            CHECK_THAT(pointe_au_dessus(d, z_natif(d, z_contact)), WithinAbs(0, 1e-3));
            CHECK_THAT(pointe_au_dessus(d, z_natif(d, z_contact + 2)), WithinAbs(2, 1e-3));
            // La butée basse du dessin : 0,6 mm d'appui au plus
            CHECK(pointe_au_dessus(d, z_natif(d, z_fichier_min)) >= -0.6f - 1e-3f);
        }
    }
    // Les trajets du guide : à 14 mm (survol), et la hauteur d'échange plus haut que tout stylo posé
    CHECK(survol >= levee_max);
    CHECK(z_echange - depassement_max - papier >= survol);
}

namespace {
/// Un stylo contre la poche, vu par la cellule : un ressort de raideur k [g/mm] dès que la buse passe sous z_touche ;
/// signe de la cellule ; muette : elle ne sent rien ; deja : force sur la pointe quand le zéro « en l'air » a été pris
struct Ressort {
    float z_touche, k, signe = -1;
    bool muette = false;
    float deja = 0;
    float vraie(float z) const { return z < z_touche ? k * (z_touche - z) : 0.f; }
    float lue(float z) const { return muette ? 0.f : signe * (vraie(z) - deja); }
};

struct Bilan {
    Suite suite;
    float force_max; ///< vraie force maximale sur la pointe [g]
    float sous_contact; ///< course sous le contact [mm]
    int pas;
};

/// Joue un palpage du départ z0 jusqu'à son arrêt (la remontée de sûreté n'est pas jouée : elle ne fait que monter)
Bilan jouer(const Palpage &p, const Ressort &r, float z0) {
    float z = z0, z_contact = NAN, fmax = r.vraie(z0), zmin = z0;
    for (int i = 0; i < 100000; ++i) {
        const float f = r.lue(z);
        const PasSuivant s = palper_pas(p, z, f, f, z_contact);
        if (s.suite != Suite::descendre) {
            return { s.suite, fmax, std::max(0.f, r.z_touche - zmin), i };
        }
        REQUIRE(s.z < z); // toujours vers le bas, jamais un pas nul
        REQUIRE(z - s.z <= approche_pas + 1e-4f);
        z = s.z;
        zmin = std::min(zmin, z);
        fmax = std::max(fmax, r.vraie(z));
    }
    FAIL("palpage sans fin");
    return {};
}
} // namespace

TEST_CASE("stylo §5 bis : seuil d'après le bruit, cellule trop agitée, limite proportionnée") {
    CHECK(seuil_bruit(0.5f, 80) == 5); // bruit faible : 5 g
    CHECK_THAT(seuil_bruit(4, 80), WithinAbs(12, 1e-4)); // 3 σ
    CHECK(seuil_bruit(4, 20) == 10); // jamais plus que la moitié de la pression visée
    CHECK(seuil_bruit(1, 10) == 5);
    CHECK_FALSE(trop_agite(5, 20));
    CHECK(trop_agite(5.1f, 20));
    CHECK(limite_pression(10) == 60);
    CHECK(limite_pression(20) == 60);
    CHECK(limite_pression(80) == 240);
    CHECK(limite_pression(200) == 250);
    CHECK(pression_visee(10, 80) == 10);
    CHECK(pression_visee(5, 80) == 10);
}

TEST_CASE("stylo §5 : palpage contre un ressort raide, force et course toujours bornées") {
    const float d = 20; // dépassement mémorisé : la pointe touche quand la buse est à Z 20
    const Palpage p = palpage_z(d, 30, 80);
    CHECK_THAT(p.z_bas, WithinAbs(17, 1e-4)); // 3 mm sous le contact attendu, sans la cellule
    CHECK_THAT(p.z_fin, WithinAbs(22, 1e-4)); // pas fins de 0,01 mm à partir de 2 mm au-dessus du contact attendu
    CHECK_THAT(p.limite, WithinAbs(240, 1e-4)); // 3 × 80 g
    for (const float k : { 500.f, 2000.f, 10000.f }) {
        for (const float signe : { -1.f, 1.f }) {
            CAPTURE(k, signe);
            // Le stylo est là où on l'attend : la pression visée, jamais plus de 80 g + un pas fin de ressort
            const Bilan b = jouer(p, { d, k, signe }, z_depart_e7());
            CHECK(b.suite == Suite::atteint);
            CHECK(b.force_max <= 80 + k * fine_pas + 1);
            CHECK(b.force_max < force_max_g + k * fine_pas);
            // Un stylo 1 mm plus long : encore dans la passe fine
            const Bilan l = jouer(p, { d + 1, k, signe }, z_depart_e7());
            CHECK(l.suite == Suite::atteint);
            CHECK(l.force_max <= 80 + k * fine_pas + 1);
            // Plus long que la mémoire (contact à Z 26, pendant l'approche par pas de 0,1 mm) : borné par un pas de 0,1 mm
            // de ressort, puis l'arrêt de sûreté
            const Bilan t = jouer(p, { 26, k, signe }, z_depart_e7());
            CHECK((t.suite == Suite::atteint || t.suite == Suite::trop_fort));
            CHECK(t.force_max <= 80 + k * approche_pas + 1);
            // Zéro faussé (la pointe appuyait de 100 g quand il a été pris) : 100 g de plus, pas davantage
            const Bilan z = jouer(p, { d, k, signe, false, 100 }, d - 100 / k);
            CHECK(z.force_max <= 100 + 80 + k * fine_pas + 1);
        }
        // §5 bis : 20 g visés (pointe fine), seuil 10 g, limite 60 g : jamais plus de 20 g + un pas fin de ressort
        const Palpage f = palpage_z(d, 10, 20);
        CHECK_THAT(f.limite, WithinAbs(60, 1e-4));
        for (const float signe : { -1.f, 1.f }) {
            const Bilan b = jouer(f, { d, k, signe }, z_depart_e7());
            CHECK((b.suite == Suite::atteint || (k > 4000 && b.suite == Suite::trop_fort))); // 10000 g/mm : 100 g par pas
            CHECK(b.force_max <= 20 + k * fine_pas + 1);
        }
        // Cellule muette : la course s'arrête 3 mm sous le contact attendu, sans elle (la force, elle, n'est pas bornée)
        const Bilan m = jouer(p, { d, k, -1, true }, z_depart_e7());
        CHECK(m.suite == Suite::course);
        CHECK_THAT(m.sous_contact, WithinAbs(course_sous_attendu, 1e-3));
        // Stylo 4 mm plus court que le précédent : rien senti à 3 mm sous l'attendu, arrêt avant tout contact
        const Bilan c = jouer(p, { d - 4, k }, z_depart_e7());
        CHECK(c.suite == Suite::course);
        CHECK(c.force_max == 0);
        // Ressort mou (20 g/mm) : pression pas atteinte, arrêt 2 mm sous le contact senti ou à la course
        const Bilan s = jouer(p, { d, 20 }, z_depart_e7());
        CHECK((s.suite == Suite::pas_atteint || s.suite == Suite::course));
        CHECK(s.sous_contact <= course_sous_attendu + fine_pas);
    }
    // Toucher du rond : arrêt au contact, et la limite de 250 g vient de la force depuis le zéro en l'air
    float zc = NAN;
    const Palpage t { 30, 33, 30, 30, 0 };
    CHECK(palper_pas(t, 32, -29, -29, zc).suite == Suite::descendre);
    CHECK(palper_pas(t, 32, -31, -31, zc).suite == Suite::atteint);
    // À la main : la tare du pas ne voit que 10 g, mais la force depuis le zéro en l'air est à 260 g : arrêt de sûreté
    zc = NAN;
    CHECK(palper_pas({ 0, 50, 30, 30, 0 }, 20, -10, -260, zc).suite == Suite::trop_fort);
}

TEST_CASE("stylo : départ de l'étape Z, 5 mm au-dessus du contact attendu, approche surveillée") {
    // Sans mémoire (0, ou pas plausible) : comme avant, de haut
    CHECK(z_depart_z(0) == z_depart_e7());
    CHECK(z_libre(0) == z_depart_e7());
    CHECK(z_depart_z(80) == z_depart_e7());
    // Dépassement de 20 : départ à 25 ; vite jusqu'à 62 seulement (le plus long stylo admis + 2, relecture R2), puis
    // force surveillée
    CHECK_THAT(z_depart_z(20), WithinAbs(25, 1e-4));
    CHECK_THAT(z_libre(20), WithinAbs(62, 1e-4));
    CHECK_THAT(z_libre(10), WithinAbs(62, 1e-4));
    CHECK_THAT(z_libre(60), WithinAbs(80, 1e-4));
    // Relecture R2 : mémoire 15, stylo de 45 mm monté ensuite : la descente rapide s'arrête 17 mm avant la pointe
    CHECK(z_libre(15) >= 45 + 2);
    for (float d = depassement_min; d <= depassement_max; d += 0.5f) {
        CHECK(z_libre(d) >= depassement_max + 2 - 1e-3f);
    }
    // Toujours au moins 15 mm de descente surveillée, et jamais sous le départ
    for (float d = depassement_min; d <= depassement_max; d += 0.5f) {
        CHECK(z_libre(d) - z_depart_z(d) >= 15 - 1e-3f);
        CHECK(z_libre(d) <= z_depart_e7());
    }
    // Un stylo plus long que la mémoire, touché pendant l'approche (0,1 mm par pas, force lue) : borné comme un palpage
    const Palpage approche { z_depart_z(20), z_depart_z(20), 30, 30, 0 };
    for (const float k : { 500.f, 2000.f, 10000.f }) {
        float zc = NAN, z = z_libre(20), fmax = 0;
        const float touche = 30; // le stylo dépasse de 30 : il touche à Z 30
        for (int i = 0; i < 1000; ++i) {
            const float f = z < touche ? -k * (touche - z) : 0.f;
            fmax = std::max(fmax, -f);
            const PasSuivant s = palper_pas(approche, z, f, f, zc);
            if (s.suite != Suite::descendre) {
                CHECK((s.suite == Suite::atteint || s.suite == Suite::trop_fort));
                break;
            }
            z = s.z;
        }
        CHECK(fmax <= 30 + k * approche_pas + 1);
    }
}

TEST_CASE("stylo, bêta .49 : mouvement continu, vitesse sûre, dépassement dû à l'arrêt") {
    // La vitesse vers la pointe est telle que seuil + raideur_ref × v × arret_latence_s reste sous la limite
    for (const float vise : { 10.f, 20.f, 80.f, 200.f }) {
        const float lim = limite_pression(vise), seuil = seuil_bruit(2, vise), v = vitesse_sure(lim, seuil);
        CAPTURE(vise, v);
        CHECK(v >= 1);
        CHECK(v <= 10);
        if (v > 1) {
            CHECK(seuil + raideur_ref * depassement_arret(v) <= lim + 1e-3f);
        }
    }
    CHECK_THAT(vitesse_sure(limite_pression(80), 6), WithinAbs(7.8, 1e-4)); // 0,117 mm d'arrêt, 234 g sur 2000 g/mm
    CHECK_THAT(vitesse_sure(limite_pression(20), 6), WithinAbs(1.8, 1e-4)); // 0,027 mm, 54 g
    // T184, R3 (relecture du lot 52) : au calage à la main, une seule vitesse pour tout le geste, la moitié de vitesse_sure
    // (1 mm/s au moins) ; après le contact, la limite seule arrête, et l'arrêt part d'elle : la force atteint au pire
    // limite + (limite − seuil) / 2 sur 2000 g/mm avec 15 ms de retard (limite + 30 g à 1 mm/s)
    for (const float vise : { 10.f, 20.f, 80.f, 120.f, 200.f }) {
        for (const float sigma : { 0.5f, 2.f, 5.f }) {
            const float lim = limite_pression(vise), seuil = seuil_bruit(sigma, vise), v = vitesse_main(lim, seuil);
            CAPTURE(vise, sigma, v);
            CHECK(v >= 1);
            CHECK(v <= vitesse_sure(lim, seuil));
            const float pic = lim + raideur_ref * depassement_arret(v);
            CHECK(pic <= lim + std::max((lim - seuil) / 2, raideur_ref * depassement_arret(1)) + 1e-3f);
            CHECK(pic < 1.5f * force_max_g);
        }
    }
    const auto pic = [](float vise, float seuil, float k) {
        const float lim = limite_pression(vise);
        return lim + k * depassement_arret(vitesse_main(lim, seuil));
    };
    CHECK_THAT(pic(80, 5, raideur_ref), WithinAbs(357.5, 1e-2)); // T184 à vitesse_sure : 475 g
    CHECK_THAT(pic(80, 5, 2 * raideur_ref), WithinAbs(475, 1e-2)); // pièce deux fois plus raide : 710 g avant R3
    CHECK_THAT(pic(200, 5, raideur_ref), WithinAbs(372.5, 1e-2)); // avant R3 : 495 g
    CHECK_THAT(pic(20, 5, raideur_ref), WithinAbs(90, 1e-2)); // 1 mm/s : la vitesse d'avant T184 après le contact
    // Avant le contact, l'arrêt part du seuil : 122,5 g pour 80 g visés (240 g à vitesse_sure)
    CHECK_THAT(5 + raideur_ref * depassement_arret(vitesse_main(limite_pression(80), 5)), WithinAbs(122.5, 1e-2));
    // Avec la latence estimée (10 ms) au lieu de la marge (15 ms) : un tiers de marge sous la limite
    CHECK(6 + raideur_ref * 7.8f * 0.010f <= 0.7f * limite_pression(80));
}

TEST_CASE("stylo : hauteur de départ de E7") {
    // Le plus long stylo admis (60 mm) arrive 20 mm au-dessus du rond (11) : pas de descente sur le rond
    CHECK(z_depart_e7() == 91);
    CHECK(z_depart_e7() - depassement_max - rond_haut == 20);
}

TEST_CASE("stylo : maillage décalé de stylo − buse") {
    // Plan incliné : la bilinéaire le rend exactement, sauf où la position cherchée sort de la grille (bords répétés)
    constexpr uint8_t nx = 21, ny = 21;
    constexpr float pas_x = 12.39f, pas_y = 10.72f;
    const auto plan = [](float x, float y) {
        return 0.1f + 0.002f * x - 0.003f * y;
    };
    std::vector<float> source(nx * ny), dest(nx * ny);
    for (int ix = 0; ix < nx; ++ix) {
        for (int iy = 0; iy < ny; ++iy) {
            source[ix * ny + iy] = plan(ix * pas_x, iy * pas_y);
        }
    }
    decaler_maillage(source.data(), dest.data(), nx, ny, pas_x, pas_y, decalage_nominal);
    // Intérieur : la correction sous la buse est celle du plateau sous la pointe
    for (int ix = 0; ix < nx - 2; ++ix) {
        for (int iy = 4; iy < ny; ++iy) {
            CHECK_THAT(dest[ix * ny + iy], WithinAbs(plan(ix * pas_x + decalage_nominal.x, iy * pas_y + decalage_nominal.y), 1e-5));
        }
    }
    // Bords répétés : dernière colonne en X (au-delà de la grille) et premières lignes en Y (en deçà)
    CHECK_THAT(dest[(nx - 1) * ny + 10], WithinAbs(plan((nx - 1) * pas_x, 10 * pas_y + decalage_nominal.y), 1e-5));
    CHECK_THAT(dest[5 * ny + 0], WithinAbs(plan(5 * pas_x + decalage_nominal.x, 0), 1e-5));

    // Décalage nul : copie
    decaler_maillage(source.data(), dest.data(), nx, ny, pas_x, pas_y, { 0, 0 });
    CHECK(dest == source);
}

TEST_CASE("stylo : empreinte du maillage") {
    std::vector<float> z(441, 0.05f);
    const uint32_t avant = empreinte(z.data(), z.size());
    CHECK(empreinte(z.data(), z.size()) == avant);
    z[200] = 0.06f;
    CHECK(empreinte(z.data(), z.size()) != avant);
}

TEST_CASE("stylo : appui borné à ± 0,2 mm par 0,02") {
    CHECK_THAT(borner_appui(0, appui_pas), WithinAbs(0.02, 1e-6));
    CHECK_THAT(borner_appui(0.19f, appui_pas), WithinAbs(0.2, 1e-6));
    CHECK_THAT(borner_appui(-0.19f, -appui_pas), WithinAbs(-0.2, 1e-6));
}

TEST_CASE("stylo relecture R1 : une tape pour l'étape d'avant n'est jamais lue par la suivante") {
    // Calage Z par le capteur (étape 20) : « À la main » (second, 2) pressé au moment où la limite saute ; le fil de
    // Marlin montre déjà « Trop de pression » (étape 30) : la tape est ignorée
    const uint32_t tape = paquet_demande(20, 2, 0);
    CHECK(lire_demande(tape, 30).demande == 0);
    CHECK(lire_demande(tape, 20).demande == 2);
    // Un pas de plateau, avec ses centièmes, pour l'étape montrée
    const DemandeLue pas = lire_demande(paquet_demande(12, 5, -10), 12);
    CHECK(pas.demande == 5);
    CHECK(pas.centiemes == -10);
    CHECK(lire_demande(paquet_demande(12, 5, 500), 12).centiemes == 500);
    CHECK(lire_demande(0, 0).demande == 0); // rien en attente
}

TEST_CASE("stylo relecture R4, D-A : cellule muette, pas d'approche proportionné") {
    // Bêta .49 : ~100 échantillons lus en 0,5 s (WaitBarrier en sautait un sur deux, idle compris) : vivante désormais
    CHECK(vie_cellule(160, 3, 497000, 500) == Vie::vivante);
    CHECK(vie_cellule(95, 3, 497000, 500) == Vie::vivante);
    CHECK(vie_cellule(40, 3, 497000, 500) == Vie::vivante); // le quart lu suffit, la cadence est là
    CHECK(vie_cellule(39, 3, 497000, 500) == Vie::peu);
    CHECK(vie_cellule(160, 0, 497000, 500) == Vie::figee); // une seule valeur
    CHECK(vie_cellule(12, 3, 37000, 500) == Vie::peu); // les échantillons ont cessé d'arriver
    CHECK(vie_cellule(0, 0, 0, 500) == Vie::peu);
    CHECK_THAT(pas_approche(limite_pression(80)), WithinAbs(0.1, 1e-6));
    CHECK_THAT(pas_approche(limite_pression(20)), WithinAbs(0.03, 1e-6));
    CHECK_THAT(pas_approche(10), WithinAbs(0.02, 1e-6));
    CHECK(palpage_z(20, 10, 20).pas_loin == pas_approche(60));
}

namespace {

/// Rond simulé : contact si la pointe est sur le disque ; compte les touchers
struct RondSimule {
    Point centre;
    float rayon = rond_diametre / 2;
    int touchers = 0;
    int erreur_au = -1; ///< ce toucher rend « erreur » (arrêt, « À la main »)

    Toucher operator()(Point p) {
        if (touchers++ == erreur_au) {
            return Toucher::erreur;
        }
        return std::hypot(p.x - centre.x, p.y - centre.y) <= rayon ? Toucher::contact : Toucher::vide;
    }
};

} // namespace

TEST_CASE("stylo F1b : rond trouvé par les bords") {
    for (const Point decale : { Point { 0, 0 }, Point { 2.3f, -1.7f }, Point { -3.9f, 3.1f } }) {
        RondSimule sim { { buse_au_rond_nominale.x - 0.7f + decale.x, buse_au_rond_nominale.y + 4.6f + decale.y } }; // T182 : relatif au nominal
        Rond r {};
        REQUIRE(chercher_rond(buse_au_rond_nominale, sim, r) == Recherche::ok);
        CHECK_THAT(r.centre.x, WithinAbs(sim.centre.x, 0.13));
        CHECK_THAT(r.centre.y, WithinAbs(sim.centre.y, 0.13));
        CHECK_THAT(r.diametre_x, WithinAbs(10, 0.26));
        CHECK_THAT(r.diametre_y, WithinAbs(10, 0.26));
        CHECK(sim.touchers <= 60); // environ une minute
    }
}

TEST_CASE("stylo §4 : recherche rapide du rond, depuis le dernier centre") {
    // Rond (pointe comprise : diamètre 10 ± 1,5) à 1 mm au plus du dernier centre, dans tous les sens : 21 touchers
    for (const float rayon : { 4.3f, 5.f, 5.5f, 5.7f }) {
        for (int a = 0; a < 8; ++a) {
            const float ang = a * 3.14159265f / 4;
            RondSimule sim { { buse_au_rond_nominale.x + std::cos(ang), buse_au_rond_nominale.y + std::sin(ang) }, rayon };
            Rond r {};
            CAPTURE(rayon, a);
            REQUIRE(chercher_rond_rapide(buse_au_rond_nominale, sim, r) == Recherche::ok);
            CHECK_THAT(r.centre.x, WithinAbs(sim.centre.x, 0.25));
            CHECK_THAT(r.centre.y, WithinAbs(sim.centre.y, 0.25));
            CHECK(sim.touchers <= 21);
        }
    }
    // Plus loin (base reposée, autre pièce) : introuvable, la recherche complète suit
    Rond r {};
    RondSimule loin { { buse_au_rond_nominale.x + 3, buse_au_rond_nominale.y } };
    CHECK(chercher_rond_rapide(buse_au_rond_nominale, loin, r) == Recherche::introuvable);
    RondSimule absent { { buse_au_rond_nominale.x + 20, buse_au_rond_nominale.y } };
    CHECK(chercher_rond_rapide(buse_au_rond_nominale, absent, r) == Recherche::introuvable);
    CHECK(absent.touchers == 1);
    RondSimule gros { buse_au_rond_nominale, 7 };
    CHECK(chercher_rond_rapide(buse_au_rond_nominale, gros, r) == Recherche::introuvable);
    // Arrêt : erreur tout de suite
    RondSimule arret { buse_au_rond_nominale };
    arret.erreur_au = 3;
    CHECK(chercher_rond_rapide(buse_au_rond_nominale, arret, r) == Recherche::erreur);
}

namespace {
/// Un feutre au-dessus du rond (rayon 5) : pointe libre de rayon rp et de longueur libre, puis un cône de rayon rc ; un
/// toucher descend la pointe de profondeur sous le dessus : le cône touche le bord s'il descend plus bas que la pointe
/// libre
struct Feutre {
    Point centre;
    float rp, libre, rc, profondeur;
    Toucher operator()(Point p) const {
        const float d = std::hypot(p.x - centre.x, p.y - centre.y);
        if (d <= rond_diametre / 2 + rp) {
            return Toucher::contact;
        }
        return profondeur > libre && d <= rond_diametre / 2 + rc ? Toucher::contact : Toucher::vide;
    }
};
} // namespace

TEST_CASE("stylo, remarque des feutres : toucher juste sous le dessus, rond plus large accepté s'il est symétrique") {
    // Profondeur d'après la souplesse mesurée au calage Z (seuil 6 g, 80 g visés)
    CHECK_THAT(profondeur_toucher(0.04f, 6, 80), WithinAbs(toucher_min, 1e-4)); // pointe raide (2000 g/mm)
    CHECK_THAT(profondeur_toucher(1.85f, 6, 80), WithinAbs(0.35, 1e-2)); // pointe molle (40 g/mm)
    CHECK_THAT(profondeur_toucher(0.7f, 6, 20), WithinAbs(0.5, 1e-4)); // feutre pinceau à 20 g (20 g/mm)
    CHECK(profondeur_toucher(NAN, 6, 80) == sous_le_dessus); // inconnue : comme avant
    CHECK(profondeur_toucher(30, 6, 80) == sous_le_dessus); // jamais plus bas que 1,5 mm
    // Feutre à cône à 1 mm de la pointe (pointe libre de rayon 0,3, cône de rayon 2,5) : à 1,5 mm sous le dessus, le cône
    // touche le bord, le rond paraît de 15 mm : refusé ; à la profondeur mesurée (0,35), seule la pointe touche
    Rond r {};
    const Feutre profond { buse_au_rond_nominale, 0.3f, 1, 2.5f, sous_le_dessus };
    CHECK(chercher_rond(buse_au_rond_nominale, profond, r) == Recherche::diametre);
    const Feutre juste { buse_au_rond_nominale, 0.3f, 1, 2.5f, profondeur_toucher(1.85f, 6, 80) };
    REQUIRE(chercher_rond(buse_au_rond_nominale, juste, r) == Recherche::ok);
    CHECK_THAT(r.centre.x, WithinAbs(buse_au_rond_nominale.x, 0.13));
    CHECK_THAT(r.diametre_x, WithinAbs(10.6, 0.3));
    REQUIRE(chercher_rond_rapide(buse_au_rond_nominale, juste, r) == Recherche::ok);
    // Le rond vu plus large mais symétrique : accepté jusqu'à 13,5 mm ; ovale ou absurde : refusé
    CHECK(rond_plausible(10, 10));
    CHECK(rond_plausible(13, 12.5f));
    CHECK_FALSE(rond_plausible(14, 14));
    CHECK_FALSE(rond_plausible(8, 8));
    CHECK_FALSE(rond_plausible(12, 10.5f)); // ovale : 1,5 mm d'écart
}

TEST_CASE("stylo F1b : spirale, rond absent, diamètre faux, arrêt") {
    // Premier toucher à côté : la spirale le trouve jusqu'à ± 6 mm
    RondSimule loin { { 17.4f + 5.9f, 168.5f - 5.9f } };
    Rond r {};
    CHECK(chercher_rond(buse_au_rond_nominale, loin, r) == Recherche::ok);
    CHECK_THAT(r.centre.x, WithinAbs(loin.centre.x, 0.13));

    RondSimule hors { { 17.4f + 20, 168.5f } };
    CHECK(chercher_rond(buse_au_rond_nominale, hors, r) == Recherche::introuvable);
    CHECK(hors.touchers == spirale_points);

    // Rond de 14 mm (autre pièce, pointe très large) : « Calage à refaire »
    RondSimule gros { buse_au_rond_nominale, 7 };
    CHECK(chercher_rond(buse_au_rond_nominale, gros, r) == Recherche::diametre);

    // Plateau sans base : tout touche, aucun bord
    struct Partout {
        Toucher operator()(Point) { return Toucher::contact; }
    };
    CHECK(chercher_rond(buse_au_rond_nominale, Partout {}, r) == Recherche::diametre);

    for (const int n : { 0, 3, 20 }) {
        RondSimule arret { buse_au_rond_nominale };
        arret.erreur_au = n;
        CHECK(chercher_rond(buse_au_rond_nominale, arret, r) == Recherche::erreur);
    }
}

TEST_CASE("stylo F1b : spirale du plus proche au plus loin") {
    CHECK(spirale(0).x == 0);
    CHECK(spirale(0).y == 0);
    float avant = 0;
    for (uint8_t i = 0; i < spirale_points; ++i) {
        const float d = std::hypot(spirale(i).x, spirale(i).y);
        CHECK(d >= avant);
        CHECK(std::abs(spirale(i).x) <= spirale_pas);
        avant = d;
    }
}

TEST_CASE("stylo F1c : poids du stylo, détecté ou non selon le bruit") {
    constexpr float echelle = -0.05f; // g par unité brute, signe de la cellule (négative quand la buse appuie)
    const auto serie = [&](float poids_g, float bruit_g, uint32_t n = 160) {
        Serie s;
        for (uint32_t i = 0; i < n; ++i) {
            const float b = (i % 2 ? bruit_g : -bruit_g); // ± bruit : écart type = bruit
            s.ajouter(100000.0 + (poids_g + b) / echelle);
        }
        return s;
    };
    const Serie vide = serie(0, 1);
    CHECK_THAT(vide.ecart_type() * std::abs(echelle), WithinAbs(1, 0.01));

    const Poids p = detecter(vide, serie(15, 1), echelle);
    CHECK(p.detecte);
    CHECK_THAT(p.poids_g, WithinAbs(15, 0.01));
    CHECK_THAT(p.seuil_g, WithinAbs(4, 0.05));

    CHECK_FALSE(detecter(vide, serie(2.5f, 0.2f), echelle).detecte); // sous 3 g
    CHECK(detecter(serie(0, 0.2f), serie(3.5f, 0.2f), echelle).detecte);
    CHECK_FALSE(detecter(serie(0, 5), serie(15, 5), echelle).detecte); // bruit de 5 g : il faut 20 g
    CHECK(detecter(serie(0, 1), serie(-15, 1), echelle).detecte); // poids vu dans l'autre sens
    CHECK_FALSE(detecter(serie(0, 1, 5), serie(15, 1, 5), echelle).detecte); // cellule muette
}

TEST_CASE("stylo F1c : nom coupé à 23 octets, entre deux caractères") {
    CHECK(couper_utf8("Noir", 4) == 4);
    const char *long_ascii = "Feutre noir tres tres long";
    CHECK(couper_utf8(long_ascii, std::strlen(long_ascii)) == 23);
    // « é » (2 octets) à cheval sur le 23e octet : il part en entier ; juste avant, il reste
    const char *accent = "Feutre vert tres fonceé et large"; // é en octets 22 et 23
    CHECK(couper_utf8(accent, std::strlen(accent)) == 22);
    const char *entier = "Feutre vert tres foncé et large"; // é en octets 21 et 22
    CHECK(couper_utf8(entier, std::strlen(entier)) == 23);
}

namespace {
/// Bord de la zone avant de la CORE One (Y_MIN_POS -19, Configuration_COREONE.h), comme y_porte du firmware
constexpr float y_porte_coreone = -19 + zone_avant_porte;
} // namespace

TEST_CASE("stylo T172 : porte fermée pendant le tracé : continuer, attendre ou arrêter") {
    constexpr float yp = y_porte_coreone;
    CHECK(yp == 119); // A7, T187e : 138 mm de l'avant de la course (l'arrêt net à 350 mm/s compris), en attendant la mesure
    // Rien de parti dans la zone : le tracé continue (appel de la boucle, ou mouvement qui reste hors de la zone)
    CHECK(decider_porte(150, absent, yp) == Porte::continuer);
    CHECK(decider_porte(150, 120, yp) == Porte::continuer);
    CHECK(decider_porte(yp, yp, yp) == Porte::continuer); // sur la butée : pas dans la zone
    // Un mouvement qui entrerait dans la zone attend la porte, puis repart seul
    CHECK(decider_porte(150, yp - 0.01f, yp) == Porte::attendre);
    CHECK(decider_porte(150, 40, yp) == Porte::attendre); // vers la position d'échange (buse en Y 40)
    // La tête ou un mouvement déjà donné au planificateur est dans la zone : arrêt net (STY-03), quel que soit le suivant
    CHECK(decider_porte(yp - 0.01f, 150, yp) == Porte::arreter);
    CHECK(decider_porte(40, 40, yp) == Porte::arreter);
    CHECK(decider_porte(40, absent, yp) == Porte::arreter);
    CHECK(decider_porte(absent, 150, yp) == Porte::arreter); // inconnu : le plus sûr
}

TEST_CASE("stylo T172 : un mouvement qui continue n'est jamais rogné par la butée avant") {
    constexpr float yp = y_porte_coreone;
    // Porte fermée, la butée fait NOLESS(but.y, y_porte) (apply_motion_limits). Tout ce qui n'arrête pas part d'au moins
    // y_porte ; s'il continue, la butée ne change pas son but ; sinon il attend (la butée ne le voit qu'une fois la porte
    // rouverte et la butée tombée)
    int continues = 0, attentes = 0;
    for (float depart = yp; depart < 222; depart += 7.3f) {
        for (float but = -19; but < 222; but += 3.1f) {
            const Porte p = decider_porte(depart, std::min(depart, but), yp);
            REQUIRE(p != Porte::arreter);
            if (p == Porte::continuer) {
                CHECK(std::max(but, yp) == but);
                ++continues;
            } else {
                CHECK(but < yp);
                ++attentes;
            }
        }
    }
    CHECK(continues > 0);
    CHECK(attentes > 0);
}

TEST_CASE("stylo T172 : plus petit Y de la file du planificateur, relue depuis sa tête") {
    // Chemin donné : 120 → 70 (dans la zone) → 150, la tête de file à 150 ; dy compté depuis la tête
    const std::vector<float> dy { 80, -50 };
    const auto lire = [&](uint8_t k) { return dy[k]; };
    CHECK_THAT(y_min_file(150, 2, lire), WithinAbs(70, 1e-4));
    CHECK_THAT(y_min_file(150, 1, lire), WithinAbs(70, 1e-4)); // le bloc 120 → 70 fini : 70 est le départ du suivant
    CHECK_THAT(y_min_file(150, 0, lire), WithinAbs(150, 1e-4)); // file vide : la tête, à l'arrêt
    // Le chemin replonge dans la zone puis en ressort : la tête et le bout de la file sont dehors, la file non
    CHECK(decider_porte(y_min_file(150, 2, lire), absent, y_porte_coreone) == Porte::arreter);
    // Blocs qui ne bougent pas en Y (X seul, levée en Z, synchronisation : dy 0)
    const auto plat = [](uint8_t) { return 0.f; };
    // De part et d'autre du bord de la zone (T187e : relatifs, la zone sera recalculée quand Y_c sera mesuré)
    const float dehors = y_porte_coreone + 2, dedans = y_porte_coreone - 6;
    CHECK_THAT(y_min_file(dehors, 31, plat), WithinAbs(dehors, 1e-4));
    CHECK(decider_porte(y_min_file(dehors, 31, plat), absent, y_porte_coreone) == Porte::continuer);
    CHECK(decider_porte(y_min_file(dedans, 31, plat), absent, y_porte_coreone) == Porte::arreter);
    // Inconnu (NaN) : le reste
    const auto nan = [](uint8_t k) { return k == 1 ? NAN : 1.f; };
    CHECK(std::isnan(y_min_file(150, 3, nan)));
    CHECK(std::isnan(y_min_file(absent, 3, plat)));
}

TEST_CASE("stylo T172 : file relue = le plus petit Y du chemin qui reste, sur des chemins tirés au hasard") {
    // Un tracé de points (buse), mis en file bloc par bloc ; l'interruption a déjà fini les plus anciens, la tête est
    // quelque part dans le premier qui reste. Le résultat ne doit jamais dépasser le vrai plus petit Y du chemin qui reste
    // (ce qui partirait dans la zone serait vu), et il vaut exactement celui du départ du premier bloc qui reste
    uint32_t graine = 12345;
    const auto hasard = [&](float a, float b) {
        graine = graine * 1664525u + 1013904223u;
        return a + (b - a) * float(graine >> 8) / float(1u << 24);
    };
    for (int essai = 0; essai < 200; ++essai) {
        constexpr uint8_t blocs = 31; // la file de 32 cases en tient 31
        std::vector<float> y(blocs + 1);
        y[0] = hasard(45, 210);
        for (uint8_t i = 1; i <= blocs; ++i) {
            y[i] = std::clamp(y[i - 1] + hasard(-40, 40), 45.f, 210.f);
        }
        const uint8_t finis = uint8_t(hasard(0, blocs)); // blocs déjà libérés
        const uint8_t n = blocs - finis;
        const auto lire = [&](uint8_t k) { return y[blocs - k] - y[blocs - k - 1]; };
        const float relu = y_min_file(y[blocs], n, lire);
        float vrai = y[finis];
        for (uint8_t i = finis; i <= blocs; ++i) {
            vrai = std::min(vrai, y[i]);
        }
        CHECK_THAT(relu, WithinAbs(vrai, 1e-3));
        // La tête est dans le premier bloc qui reste : ce qui reste vraiment n'est jamais plus bas que le relu
        const float tete = y[finis] + (y[finis + 1] - y[finis]) * hasard(0, 1);
        float reste = std::min(tete, y[finis + 1]);
        for (uint8_t i = finis + 1; i <= blocs; ++i) {
            reste = std::min(reste, y[i]);
        }
        CHECK(reste >= relu - 1e-3f);
    }
}

TEST_CASE("stylo T175 : décompte « Départ dans N s » avant tout départ ou reprise automatique") {
    CHECK(porte_decompte_ms == 3000);
    CHECK(secondes_restantes(3000) == 3);
    CHECK(secondes_restantes(2001) == 3);
    CHECK(secondes_restantes(2000) == 2);
    CHECK(secondes_restantes(1) == 1);
    CHECK(secondes_restantes(0) == 0); // fini : le départ
    CHECK(secondes_restantes(-40) == 0);
}

TEST_CASE("stylo A2 : le décompte ne compte que s'il est à l'écran") {
    CHECK(decompte_vu_ms == 500);
    CHECK_FALSE(decompte_visible(0, 1000)); // l'écran n'a jamais confirmé
    CHECK(decompte_visible(1000, 1000));
    CHECK(decompte_visible(1000, 1499)); // une confirmation par tour de l'interface (100 ms) : large marge
    CHECK_FALSE(decompte_visible(1000, 1500)); // 500 ms sans confirmation : caché (boîte de message, veille), on repart de 3 s
    CHECK(decompte_visible(0xfffffff0u, 0x100u)); // l'heure repasse par 0
    CHECK_FALSE(decompte_visible(0xfffffff0u, 0x300u));
    // R-a : au départ, une confirmation de moins de 150 ms (pas la traîne de 500 ms)
    CHECK(decompte_depart_ms == 150);
    CHECK_FALSE(decompte_frais(0, 1000));
    CHECK(decompte_frais(1000, 1149));
    CHECK_FALSE(decompte_frais(1000, 1150));
    CHECK(decompte_visible(1000, 1400)); // encore « visible » (le décompte ne repart pas de 3 s)…
    CHECK_FALSE(decompte_frais(1000, 1400)); // … mais trop vieux pour partir : on attend la confirmation suivante
    CHECK(decompte_frais(0xffffffc0u, 0x40u)); // l'heure repasse par 0 : 128 ms
}

TEST_CASE("stylo R8, C6 : capteur de porte : fermée tout de suite pour les protections, stable 30 ms pour l'arrêt net") {
    constexpr uint8_t absent_ = 0, ouverte = 1, fermee = porte_fermee_lue; // buddy::DoorSensor::State
    FiltrePorte f;
    CHECK(f.lire(ouverte, 1000) == ouverte); // la première lecture est prise telle quelle
    // Une lecture « fermée » : prise tout de suite pour la butée et les attentes (C6), pas pour l'arrêt net (R8)
    CHECK(f.lire(fermee, 1001) == fermee);
    CHECK_FALSE(f.fermee_stable);
    // De nouveau ouverte : la butée ne tombe qu'après 3 lectures « ouverte » couvrant 30 ms
    CHECK(f.lire(ouverte, 1002) == fermee);
    CHECK(f.lire(ouverte, 1010) == fermee);
    CHECK(f.lire(ouverte, 1031) == fermee); // 3 lectures, 29 ms
    CHECK(f.lire(ouverte, 1032) == ouverte); // 30 ms
    // Fermée pour de bon : l'arrêt net à la 3e lecture pareille, 30 ms après la première, pas avant
    CHECK(f.lire(fermee, 1100) == fermee);
    CHECK(f.lire(fermee, 1110) == fermee);
    CHECK(f.lire(fermee, 1129) == fermee);
    CHECK_FALSE(f.fermee_stable); // 3 lectures, 29 ms
    CHECK(f.lire(fermee, 1130) == fermee);
    CHECK(f.fermee_stable);
    // Une lecture parasite « ouverte », porte fermée : la butée reste ; l'arrêt net doit attendre 30 ms de nouveau
    CHECK(f.lire(ouverte, 1131) == fermee);
    CHECK_FALSE(f.fermee_stable);
    CHECK(f.lire(fermee, 1132) == fermee);
    CHECK_FALSE(f.fermee_stable);
    // C6, le banc de la relecture : capteur intermittent, 6 lectures « fermée » sur 7 pendant 2 s : la porte reste vue
    // fermée pour les protections (avant : vue ouverte, plus de butée ni d'attente)
    FiltrePorte g;
    CHECK(g.lire(ouverte, 0) == ouverte);
    uint8_t vu = ouverte;
    for (uint32_t ms = 10, k = 0; ms < 2000; ms += 5, ++k) {
        vu = g.lire(k % 7 == 6 ? ouverte : fermee, ms);
        CHECK(vu == fermee);
    }
    // Capteur absent : un autre état que « fermée », pris seulement stable, comme « ouverte »
    CHECK(g.lire(absent_, 2000) == fermee);
    CHECK(g.lire(absent_, 2010) == fermee);
    CHECK(g.lire(absent_, 2030) == absent_);
    // Heure qui repasse par 0 (ticks_ms sur 32 bits)
    FiltrePorte h;
    CHECK(h.lire(fermee, 0xffffffe0u) == fermee);
    CHECK(h.lire(fermee, 0xfffffff0u) == fermee);
    CHECK_FALSE(h.fermee_stable);
    CHECK(h.lire(fermee, 0xfffffffeu) == fermee);
    CHECK(h.fermee_stable); // 3 lectures, 30 ms
    CHECK(h.lire(ouverte, 0xffffffffu) == fermee);
    CHECK(h.lire(ouverte, 10) == fermee);
    CHECK(h.lire(ouverte, 29) == ouverte); // 3 lectures, 30 ms par-dessus 0
}

TEST_CASE("stylo T176 : hauteur calée sur la feuille ou dans la poche, selon M2021 X Y") {
    const Rect boite { 40, 60, 100, 120 }; // l'exemple du contrat (§1.6)
    CHECK(lieu_calage_z(boite, 40, 60) == LieuZ::feuille); // le premier point du premier trait, au coin de la boîte
    CHECK(lieu_calage_z(boite, 70, 90) == LieuZ::feuille);
    CHECK(lieu_calage_z(boite, 100, 120) == LieuZ::feuille); // bords compris
    CHECK(lieu_calage_z(boite, absent, absent) == LieuZ::poche); // ancien fichier
    CHECK(lieu_calage_z(boite, 40, absent) == LieuZ::poche); // un seul des deux
    CHECK(lieu_calage_z(boite, absent, 60) == LieuZ::poche);
    CHECK(lieu_calage_z(boite, 39.9f, 60) == LieuZ::poche); // hors de la boîte : peut-être sur une barre du cadre
    CHECK(lieu_calage_z(boite, 40, 120.1f) == LieuZ::poche);
    CHECK(lieu_calage_z(boite, -5, 60) == LieuZ::poche);
}

TEST_CASE("stylo T176 : feuille -> machine, comme les décalages du fichier") {
    // Le coin de la feuille, buse au rond nominal : (40,25 ; 31,9), comme « feuille -> machine -> feuille »
    const Point coin = buse_sur_feuille(buse_au_rond_nominale, { 0, 0 });
    CHECK_THAT(coin.x, WithinAbs(40.25, 1e-4));
    CHECK_THAT(coin.y, WithinAbs(31.9, 1e-4));
    // Le toucher tombe là où le fichier mettra la pointe : logique = natif + décalages, pour tout calage X/Y lu
    const Entree e { { 40, 60, 100, 120 }, 2 };
    for (const Point br : { buse_au_rond_nominale, Point { 20.3f, 160.2f }, Point { 9.4f, 170.1f } }) {
        const Decalages d = decalages(br, 30);
        const Rect b = butees(e, d);
        const Point p0 = buse_sur_feuille(br, { 40, 60 });
        CHECK_THAT(p0.x, WithinAbs(b.x0, 1e-4));
        CHECK_THAT(p0.y, WithinAbs(b.y0, 1e-4));
        const Point p = buse_sur_feuille(br, { 73.5f, 101.25f });
        CHECK_THAT(p.x + d.x, WithinAbs(73.5, 1e-4));
        CHECK_THAT(p.y + d.y, WithinAbs(101.25, 1e-4));
    }
}

TEST_CASE("stylo T176 : palpage sur la feuille, mêmes protections que la poche, course plus courte") {
    constexpr float d_poche = 30.f, attendu = d_poche + papier;
    const Palpage p = palpage_feuille(attendu, 6, 80);
    const Palpage q = palpage_z(attendu, 6, 80);
    CHECK_THAT(p.z_bas, WithinAbs(attendu - feuille_course, 1e-4)); // jamais plus d'1 mm sous l'attendu (3 dans la poche)
    CHECK_THAT(p.z_fin, WithinAbs(attendu + feuille_dessus, 1e-4));
    CHECK(p.seuil == q.seuil);
    CHECK(p.but == q.but);
    CHECK(p.limite == q.limite);
    CHECK(p.apres_contact == q.apres_contact);
    CHECK(p.pas_loin == q.pas_loin);
    CHECK(palpage_feuille(7.3f, 6, 80).z_bas == e8_buse_z_min); // jamais sous Z 7
    // Papier à sa place, gondolé (+0,4) ou plus bas (−0,3) : la pression visée atteinte, la force sous la limite, et le
    // dépassement de la feuille retenu, papier déduit
    for (const float ecart : { 0.f, 0.4f, -0.3f }) {
        const Ressort ici { attendu + ecart, 2000 };
        const Bilan b = jouer(p, ici, attendu + survol);
        CHECK(b.suite == Suite::atteint);
        CHECK(b.force_max < p.limite);
        const float z = ici.z_touche - b.sous_contact;
        CHECK_THAT(depassement_feuille(d_poche, z), WithinAbs(z - papier, 1e-4));
    }
    // Rien sous la pointe à 1,5 mm sous l'attendu, ou cellule muette : la course s'arrête à 1 mm sous l'attendu
    const Bilan rien = jouer(p, Ressort { attendu - 1.5f, 2000 }, attendu + survol);
    CHECK(rien.suite == Suite::course);
    CHECK(rien.force_max == 0);
    const Bilan muette = jouer(p, Ressort { attendu, 2000, -1, true }, attendu + survol);
    CHECK(muette.suite == Suite::course);
    CHECK_THAT(muette.sous_contact, WithinAbs(feuille_course, 1e-3));
}

TEST_CASE("stylo T176, A6 : dépassement lu sur la feuille, refusé s'il est loin de l'attendu") {
    CHECK_THAT(depassement_feuille(30, 30.1f), WithinAbs(30.0, 1e-4)); // papier à sa place : le même
    CHECK_THAT(depassement_feuille(30, 30.45f), WithinAbs(30.35, 1e-4)); // feuille plus haute de 0,35 : la feuille compte
    CHECK_THAT(depassement_feuille(30, 29.6f), WithinAbs(29.5, 1e-4));
    CHECK_THAT(depassement_feuille(30, 31.1f), WithinAbs(31.0, 1e-4)); // 1 mm tout juste : encore la feuille
    // A6 : plus d'1 mm d'écart, jamais la poche en silence (la pointe appuierait d'autant plus) : refusé, le calage le dit
    CHECK(std::isnan(depassement_feuille(30, 31.2f)));
    CHECK(std::isnan(depassement_feuille(30, 28.9f)));
    CHECK(std::isnan(depassement_feuille(30, absent)));
    CHECK(feuille_plus_haute_mm(30, 31.2f) == 1); // « La feuille est 1 mm plus haute que prévu. »
    CHECK(feuille_plus_haute_mm(30, 31.7f) == 2);
    CHECK(feuille_plus_haute_mm(30, 33.7f) == 4);
    CHECK(feuille_plus_haute_mm(30, 30.45f) == 0); // acceptée
    CHECK(feuille_plus_haute_mm(30, 28.9f) == 0); // plus basse : pas « plus haute »
    // Le scénario de la relecture : carton de 1,5 mm sous la feuille, la pression visée atteinte 1,5 mm plus haut
    constexpr float d_poche = 30.f, attendu = d_poche + papier;
    const Palpage p = palpage_feuille(attendu, 6, 80);
    const Ressort carton { attendu + 1.5f, 2000 };
    const Bilan b = jouer(p, carton, attendu + survol);
    CHECK(b.suite == Suite::atteint);
    const float z = carton.z_touche - b.sous_contact;
    CHECK(std::isnan(depassement_feuille(d_poche, z)));
    CHECK(feuille_plus_haute_mm(d_poche, z) >= 1);
}

TEST_CASE("stylo T178 : premier calage par le capteur, sans dépassement connu") {
    // Pas de mémoire (0), ou pas plausible : premier calage
    CHECK_FALSE(depassement_valide(0));
    CHECK(depassement_valide(depassement_min));
    CHECK(depassement_valide(depassement_max));
    CHECK_FALSE(depassement_valide(depassement_max + 0.5f));
    // Départ : la descente rapide s'arrête à Z 91, où la pointe du plus long stylo admis (60 mm) est encore à 31 mm de la
    // tôle : aucun stylo de 7 à 60 mm n'y touche, le zéro est pris pointe en l'air
    CHECK(z_libre(0) == z_depart_e7());
    CHECK(z_depart_e7() - depassement_max >= 30);
    for (const float pression : { 20.f, 80.f, 200.f }) {
        const float seuil = seuil_bruit(2, pression);
        const Palpage p = palpage_premier(seuil, pression);
        const Palpage q = palpage_z(25, seuil, pression);
        // Bornes : jamais sous Z 7 (R7, la seule course qui ne dépend pas de la cellule) ; pas fins seulement après le
        // contact ; seuil, pression visée, course après le contact, limite et pas d'approche : ceux du calage connu
        CHECK(p.z_bas == e8_buse_z_min);
        CHECK(p.z_fin == e8_buse_z_min);
        CHECK(p.seuil == q.seuil);
        CHECK(p.but == q.but);
        CHECK(p.apres_contact == q.apres_contact);
        CHECK(p.limite == q.limite);
        CHECK(p.limite == limite_pression(pression));
        CHECK(p.pas_loin == q.pas_loin);
    }
    // C1 : l'approche en un mouvement du premier calage est plafonnée à 3 mm/s (le calage connu garde vitesse_sure) :
    // l'arrêt dépasse le seuil de 90 g sur 2000 g/mm, au lieu d'atteindre la limite ; 84 mm en 28 s
    CHECK(palpage_premier(6, 80).vitesse_max == premier_vitesse_max);
    CHECK(palpage_z(25, 6, 80).vitesse_max == 10);
    const float v80 = std::min(vitesse_sure(limite_pression(80), 6), palpage_premier(6, 80).vitesse_max);
    CHECK(v80 == 3);
    CHECK_THAT(raideur_ref * depassement_arret(v80), WithinAbs(90, 1e-3));
    CHECK((z_depart_e7() - e8_buse_z_min) / v80 <= 30);
    const float v20 = std::min(vitesse_sure(limite_pression(20), 10), palpage_premier(10, 20).vitesse_max);
    CHECK(v20 == vitesse_sure(limite_pression(20), 10)); // pointe fine : déjà plus lente (1,7 mm/s)
    const Palpage p = palpage_premier(6, 80);
    for (const float d : { 7.5f, 15.f, 25.f, 44.f, 59.5f }) {
        for (const float k : { 500.f, 2000.f, 10000.f }) {
            for (const float signe : { -1.f, 1.f }) {
                CAPTURE(d, k, signe);
                // Contre un ressort, tout stylo de 7 à 60 mm : la pression visée (ou l'arrêt de sûreté pour un ressort très
                // raide), jamais plus que la pression visée + un pas d'approche de ressort
                const Bilan b = jouer(p, { d, k, signe }, z_depart_e7());
                CHECK((b.suite == Suite::atteint || (k > 4000 && b.suite == Suite::trop_fort)));
                CHECK(b.force_max <= 80 + k * p.pas_loin + 1);
                // Nombre de pas : l'approche (par pas de pas_loin dans ce jeu ; sur la machine, un seul mouvement surveillé),
                // puis au plus la course après le contact en pas fins
                CHECK(b.pas <= int((z_depart_e7() - d) / p.pas_loin) + int(p.apres_contact / fine_pas) + 3);
                CHECK(b.sous_contact <= p.apres_contact + fine_pas);
            }
        }
    }
    // Arrêt sur la force : un ressort de 2000 g/mm, pointe à 20 mm : sous la limite
    const Bilan f = jouer(p, { 20, 2000 }, z_depart_e7());
    CHECK(f.suite == Suite::atteint);
    CHECK(f.force_max < p.limite);
    // Arrêt en bout de course : rien sous la pointe jusqu'à Z 7 (stylo absent, ou plus court que 7 mm), sans force
    const Bilan rien = jouer(p, { 5, 2000 }, z_depart_e7());
    CHECK(rien.suite == Suite::course);
    CHECK(rien.force_max == 0);
    // Cellule muette : seule la course arrête, à Z 7 (sur la machine, la cellule qui se tait en plein mouvement l'arrête net,
    // et une cellule figée est écartée au zéro)
    const Bilan muette = jouer(p, { 20, 2000, -1, true }, z_depart_e7());
    CHECK(muette.suite == Suite::course);
    CHECK_THAT(muette.sous_contact, WithinAbs(20 - e8_buse_z_min, 1e-3));
}

TEST_CASE("stylo T180 : ventilateur du heatbreak pendant G29, éteint seulement en mode stylo, froid et voulu éteint") {
    CHECK(ventilateur_eteint_g29(true, 0, 30)); // mode stylo, buse froide, régulation qui le veut éteint : éteint
    CHECK_FALSE(ventilateur_eteint_g29(false, 0, 30)); // hors du mode stylo : à fond, comme Prusa
    CHECK_FALSE(ventilateur_eteint_g29(true, 55, 30)); // la régulation le veut allumé (heatbreak chaud) : à fond
    CHECK_FALSE(ventilateur_eteint_g29(true, 1, 30));
    CHECK(ventilateur_eteint_g29(true, 0, 44.9f));
    CHECK_FALSE(ventilateur_eteint_g29(true, 0, buse_ventilateur_c)); // au seuil où Prusa ne l'éteint jamais : à fond
    CHECK_FALSE(ventilateur_eteint_g29(true, 0, buse_max_c)); // départ du mode stylo permis jusqu'à 50 °C : à fond là
    CHECK_FALSE(ventilateur_eteint_g29(true, 0, absent)); // température inconnue : à fond
    CHECK(buse_ventilateur_c <= buse_max_c);
}

TEST_CASE("stylo T182b : un contact vu en l'air à chaque toucher fait une ligne de touchers sans trouver le rond") {
    // Avant T182b, les touchers se comptaient depuis le zéro du début de la recherche : après le premier vrai contact, un
    // reste de force au-delà du seuil fait voir un « contact » dès le départ de chaque toucher. Le rond est à (−1,65 ; −7)
    // du départ, comme sur la .51 (nouvelle pièce, ancienne cote) : les quatre premiers points de la spirale le manquent,
    // le cinquième le touche
    const Point depart = buse_au_rond_nominale;
    RondSimule rond { { depart.x - 1.65f, depart.y - 7 } };
    std::vector<Point> vus;
    bool reste = false;
    const auto avec_reste = [&](Point p) {
        vus.push_back(p);
        if (reste) {
            return Toucher::contact; // en l'air : le reste de force
        }
        const Toucher t = rond(p);
        reste = t == Toucher::contact;
        return t;
    };
    Rond r {};
    CHECK(chercher_rond(depart, avec_reste, r) == Recherche::diametre); // « Calage à refaire », puis à la main
    // Après le premier contact, la recherche du bord avance sur une ligne, 1 mm par toucher, sans jamais finir sur le vide
    REQUIRE(vus.size() >= 6);
    size_t premier = 0;
    while (premier < vus.size() && std::hypot(vus[premier].x - rond.centre.x, vus[premier].y - rond.centre.y) > rond.rayon) {
        ++premier;
    }
    CHECK(premier == 4);
    REQUIRE(premier + 1 < vus.size());
    const size_t ligne = vus.size() - premier - 1;
    CHECK(ligne == size_t(bord_max / bord_pas)); // 12 touchers alignés
    for (size_t k = premier + 1; k < vus.size(); ++k) {
        CHECK_THAT(vus[k].y, WithinAbs(vus[premier].y, 1e-4));
        CHECK_THAT(vus[k].x - vus[k - 1].x, WithinAbs(bord_pas, 1e-4));
    }
    // T182b : une tare par toucher, pointe en l'air : le reste ne compte plus, le rond est trouvé
    RondSimule tare { rond.centre };
    Rond t {};
    CHECK(chercher_rond(depart, tare, t) == Recherche::ok);
    CHECK_THAT(t.centre.x, WithinAbs(rond.centre.x, 0.13));
    CHECK_THAT(t.centre.y, WithinAbs(rond.centre.y, 0.13));
}

TEST_CASE("stylo T185, R6 : la course montrée quand le stylo n'est pas senti où on l'attendait") {
    CHECK(course_montree(20) == 3); // 3 mm sous le contact attendu
    CHECK(course_montree(10) == 3);
    CHECK(course_montree(9.4f) == 2); // stylo très court : la course s'arrête à Z 7
    CHECK(course_montree(8.6f) == 2);
    CHECK(course_montree(8) == 1);
    CHECK(course_montree(7.9f) == 0); // moins d'1 mm : l'écran le dit (avant : « 1 mm », puis « 0 mm » sous 7,5)
    CHECK(course_montree(7.3f) == 0);
    CHECK(course_montree(depassement_min) == 0);
}

TEST_CASE("stylo R4 : un contact impossible pendant la recherche du rond fait refaire le toucher") {
    const float d = 20, dessus_max = d + rond_haut + rond_haut_tolerance; // 32,5 : pointe sur le plus haut dessus possible
    const float haut0 = dessus_max + au_dessus_du_rond; // 33,5 : départ des touchers avant le premier contact
    // Avant le premier contact : plus haut que le plus haut dessus possible du rond, c'est en l'air
    CHECK(contact_impossible(haut0 - 0.01f, false, dessus_max, haut0)); // contact dès le départ (faux contact)
    CHECK(contact_impossible(dessus_max + 0.1f, false, dessus_max, haut0));
    CHECK_FALSE(contact_impossible(dessus_max - 0.1f, false, dessus_max, haut0));
    CHECK_FALSE(contact_impossible(d + rond_haut - rond_haut_tolerance, false, dessus_max, haut0)); // le plus bas dessus possible
    // Après le premier contact (dessus senti à 31, haut = 32) : à moins de 0,5 mm sous « haut », c'est en l'air
    const float haut = 31 + au_dessus_du_rond;
    CHECK(contact_impossible(haut - 0.01f, true, dessus_max, haut));
    CHECK(contact_impossible(31.6f, true, dessus_max, haut));
    CHECK_FALSE(contact_impossible(31.4f, true, dessus_max, haut));
    CHECK_FALSE(contact_impossible(31, true, dessus_max, haut)); // le dessus senti
    // L'attente avant la tare, dans ce que propose la relecture (150 à 300 ms ; Prusa : 300 ms avant un palpage)
    CHECK(toucher_pose_ms >= 150);
    CHECK(toucher_pose_ms <= 300);
    CHECK(toucher_refaits_max == 2);
}

TEST_CASE("stylo T183 : le toucher de la hauteur dans la poche tourne sur 5 points, loin des murs, tous mesurés") {
    CHECK(point_poche(0).x == point_calage_z.x); // le premier : le point d'avant
    CHECK(point_poche(0).y == point_calage_z.y);
    for (uint8_t i = 0; i < poche_points; ++i) {
        CAPTURE(int(i));
        const Point p = point_poche(i);
        // Dans la poche mesurée, assez loin des murs pour le corps d'un stylo de Ø 20 et l'incertitude avant le calage X/Y
        CHECK(p.x >= poche.x0 + poche_marge.x);
        CHECK(p.x <= poche.x1 - poche_marge.x);
        CHECK(p.y >= poche.y0 + poche_marge.y);
        CHECK(p.y <= poche.y1 - poche_marge.y);
        // Chaque point loin des autres (une pointe de feutre marque 1 à 3 mm) ; la suite recommence au premier
        for (uint8_t j = 0; j < i; ++j) {
            CHECK(std::hypot(p.x - point_poche(j).x, p.y - point_poche(j).y) >= 3);
        }
        CHECK(point_poche(uint8_t(i + poche_points)).y == p.y);
        // Relecture D-E : chaque point est dans la zone mesurée du plateau, avec la marge du maillage et celle de R6
        for (const Rect boite : { Rect { 40, 40, 100, 100 }, Rect { 100, 0, 143, 30 }, Rect { 5, 0, 143, 210 } }) {
            const Rect zm = zone_mesure(boite);
            CHECK(zm.x0 <= rond_nominal.x + p.x - maillage_marge - plausible_mm);
            CHECK(zm.x1 >= rond_nominal.x + p.x + maillage_marge + plausible_mm);
            CHECK(zm.y0 <= rond_nominal.y + p.y - maillage_marge - plausible_mm);
            CHECK(zm.y1 >= rond_nominal.y + p.y + maillage_marge + plausible_mm);
        }
    }
    // La place utile de la poche en Y (+29 → +51) est prise : de +30 à +50
    CHECK_THAT((poche_points - 1) * poche_pas, WithinAbs(20, 1e-4));
}
