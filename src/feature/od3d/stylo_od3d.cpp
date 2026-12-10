/// @file
#include "stylo_od3d.hpp"
#include "stylo_math_od3d.hpp"
#include "sleep_od3d.hpp"
#include "store_od3d.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include <common/marlin_server.hpp>
#include <common/marlin_vars.hpp>
#include <core/serial.h>
#include <feature/bedlevel/bedlevel.h>
#include <feature/gcode_exception/gcode_exception.hpp>
#include <feature/prusa/crash_recovery.hpp>
#include <gcode/gcode.h>
#include <gcode/inject_queue_actions.hpp>
#include <Marlin.h>
#include <module/motion.h>
#include <module/planner.h>
#include <module/probe.h>
#include <module/temperature.h>

namespace od3d::stylo {

std::atomic<bool> sans_reprise_ = false;

namespace {

    using namespace stylo_math;

    // ---- Échange avec l'écran ----

    std::atomic<Etape> st_etape = Etape::aucune;
    std::atomic<uint8_t> st_stylo = 0;
    std::atomic<uint8_t> st_stylos = 0;
    std::atomic<bool> st_blanc = false;
    std::atomic<int16_t> st_valeurs[4] {};
    std::atomic<uint32_t> st_demande = 0; ///< Demande << 16 | centièmes
    char st_nom[24] = ""; ///< écrit avant st_etape, qui le publie
    std::atomic<bool> monte_ = false; ///< copie de od3d_stylo_monte, lue sans verrou (origine refusée)

    // ---- Séance (fil de Marlin) ----

    bool actif = false; ///< de M2020 à restaurer()
    bool fichier_stylo = false; ///< de PrintInit à la fin de l'impression
    bool blanc = false; ///< essai à blanc
    bool xy_cale = false; ///< calage X/Y fait pendant cette séance : E7b le propose
    bool z_cale = false; ///< décalages du dessin posés : la hauteur de survol est connue
    bool moteurs_tenus = false;
    Entree entree {};
    Point buse_rond {}; ///< buse quand la pointe est au centre du rond
    float depassement = 0; ///< Z natif de la buse, pointe sur la tôle
    bool maillage_stylo = false; ///< maillage de Marlin décalé par une séance stylo (raccourci « plusieurs feuilles »)
    uint32_t maillage_empreinte = 0;

    /// Ce que le mode change, noté par preparer() et remis par restaurer()
    struct Sauve {
        bool pose;
        axis_limits_t butees;
        bool butees_actives;
        xyz_pos_t decalage;
        xyz_feedrate_t vitesses_max; ///< M203 X Y Z
        float accel, accel_trajet; ///< M204 P T
        int16_t vitesse_pct;
        float fondu;
        bool nivellement;
        bool crash_actif;
    };
    Sauve sauve {};

    constexpr size_t points = GRID_MAX_POINTS_X * GRID_MAX_POINTS_Y;

    enum class Reponse : uint8_t {
        arret,
        valider,
        second,
        trop_bas, ///< E8 : la buse est déjà au plus bas et on demande encore à descendre
    };

    /// Où les pas de l'écran peuvent amener la buse (natif)
    struct Bornes {
        xyz_pos_t min, max;
        bool refus_bas; ///< descendre sous min.z : R7
    };

    Bornes bornes(Point min, Point max, float z_min, bool refus_bas) {
        Bornes b {};
        b.min.set(min.x, min.y, z_min);
        b.max.set(max.x, max.y, z_echange);
        b.refus_bas = refus_bas;
        return b;
    }

    bool arret() {
        return planner.draining() || marlin_server::aborting_or_aborted() || gcode_exceptions().is_unwinding();
    }

    void maj_sans_reprise() {
        sans_reprise_ = actif || monte_;
    }

    void set_monte(bool monte) {
        if (od3d_store().od3d_stylo_monte.get() != monte) {
            od3d_store().od3d_stylo_monte.set(monte);
        }
        monte_ = monte;
        if (monte != moteurs_tenus) {
            moteurs_tenus = monte;
            od3d::sleep::hold_motors(monte); // stylo monté : X et Y ne se coupent jamais (ni Prusa ni la veille)
        }
        maj_sans_reprise();
    }

    int16_t degres(float t) {
        return std::isfinite(t) ? int16_t(std::lround(t)) : 0;
    }

    /// Z d'abord s'il monte, puis X/Y, puis Z s'il descend
    void aller(float x, float y, float z) {
        plan_park_move_to(x, y, z, vitesse_xy, vitesse_z, Segmented::yes);
        planner.synchronize();
    }

    /// Montre l'étape e et attend un bouton de l'écran ; les pas demandés sont faits ici, dans les bornes b
    Reponse attendre(Etape e, const Bornes *b = nullptr) {
        st_demande = 0;
        st_etape = e;
        for (;;) {
            idle(true);
            if (arret()) {
                return Reponse::arret;
            }
            const uint32_t d = st_demande.exchange(0);
            const Demande k = Demande(d >> 16);
            if (k == Demande::valider) {
                return Reponse::valider;
            }
            if (k == Demande::second) {
                return Reponse::second;
            }
            if (!b || k < Demande::pas_x || k > Demande::pas_z) {
                continue;
            }
            const auto axe = AxisEnum(uint8_t(k) - uint8_t(Demande::pas_x));
            xyz_pos_t cible = current_position.xyz();
            cible[axe] += int16_t(d & 0xffff) / 100.f;
            if (b->refus_bas && axe == Z_AXIS && cible.z < b->min.z && current_position.z <= b->min.z + 0.001f) {
                return Reponse::trop_bas;
            }
            cible[axe] = std::clamp(cible[axe], b->min[axe], b->max[axe]);
            aller(cible.x, cible.y, cible.z);
        }
    }

    /// E2 : jusqu'à buse ≤ 50 °C et plateau ≤ 40 °C (lues seulement)
    bool refroidir() {
        for (;;) {
            const float buse = Temperature::degHotend(0), plateau = Temperature::degBed();
            if (buse <= buse_max_c && plateau <= plateau_max_c) {
                return true;
            }
            st_valeurs[0] = degres(buse);
            st_valeurs[1] = degres(buse_max_c);
            st_valeurs[2] = degres(plateau);
            st_valeurs[3] = degres(plateau_max_c);
            st_etape = Etape::refroidir;
            idle(true);
            if (arret()) {
                return false;
            }
        }
    }

    Point memorise_xy() {
        const auto m = od3d_store().od3d_stylo_xy.get();
        const Point p { m[0] / 100.f, m[1] / 100.f };
        return (m[0] || m[1]) && plausible(p) ? p : buse_au_rond_nominale;
    }

    /// Le maillage de Marlin, nivellement coupé : la correction lue sous la buse est celle du plateau sous la pointe
    void decaler() {
        float *copie = static_cast<float *>(malloc(sizeof(ubl.z_values)));
        // shortcut: tas plein (1,8 Ko) : maillage laissé sous la buse, ≤ 0,2 mm d'écart sur un plateau bombé
        if (copie) {
            memcpy(copie, &ubl.z_values[0][0], sizeof(ubl.z_values));
            decaler_maillage(copie, &ubl.z_values[0][0], GRID_MAX_POINTS_X, GRID_MAX_POINTS_Y, MESH_X_DIST, MESH_Y_DIST, decalage_nominal);
            free(copie);
        }
        maillage_stylo = true;
        maillage_empreinte = empreinte(&ubl.z_values[0][0], points);
    }

    /// Après l'origine et la mesure du plateau (ou tout de suite, raccourci) : maillage décalé, nivellement sans fondu,
    /// vitesses plafonnées, détection de choc coupée, plateau à Z 120, puis « Posez la base » (E5)
    void preparer() {
        if (!maillage_stylo) {
            set_bed_leveling_enabled(false);
            decaler();
        }
        if (!sauve.pose) {
            const user_planner_settings_t &u = planner.user_settings;
            sauve = { true, soft_endstop, soft_endstops_enabled, position_shift, {}, u.acceleration, u.travel_acceleration, feedrate_percentage, planner.z_fade_height, planner.leveling_active, crash_s.is_active() };
            sauve.vitesses_max.set(u.max_feedrate_mm_s[X_AXIS], u.max_feedrate_mm_s[Y_AXIS], u.max_feedrate_mm_s[Z_AXIS]);
        }
        user_planner_settings_t s = planner.user_settings;
        s.max_feedrate_mm_s[X_AXIS] = std::min(sauve.vitesses_max.x, vitesse_xy);
        s.max_feedrate_mm_s[Y_AXIS] = std::min(sauve.vitesses_max.y, vitesse_xy);
        s.max_feedrate_mm_s[Z_AXIS] = std::min(sauve.vitesses_max.z, vitesse_z);
        s.acceleration = s.travel_acceleration = acceleration;
        planner.apply_settings(s);
        crash_s.deactivate(); // une origine X/Y en plein tracé effacerait les décalages
        set_z_fade_height(0, false);
        set_bed_leveling_enabled(true);
        do_blocking_move_to_z(z_echange, vitesse_z);
        attendre(Etape::base); // la suite est M2021, qui montre l'étape suivante
    }

    /// R5 : la buse atteint-elle toute la boîte ? Sinon le dire, puis arrêter l'impression
    bool atteinte_ok() {
        const Atteinte a = atteignable(butees(entree, decalages(buse_rond, depassement)));
        if (a.ok()) {
            return true;
        }
        st_valeurs[0] = int16_t(a.haut ? a.haut : a.ailleurs);
        if (attendre(a.haut ? Etape::refus_haut : Etape::refus_atteinte) == Reponse::valider) {
            marlin_server::print_abort();
        }
        return false;
    }

    enum class Calage : uint8_t {
        arret,
        ok,
        e6, ///< refus : retour à « Stylo i sur n »
    };

    /// E7b ou E7 (calage X/Y), R5, puis E8 (calage Z)
    Calage caler() {
        bool refaire = !xy_cale;
        if (xy_cale) {
            const Reponse r = attendre(Etape::garder_xy);
            if (r == Reponse::arret) {
                return Calage::arret;
            }
            refaire = r == Reponse::second;
        }
        const float z0 = z_depart_e7(od3d_store().od3d_stylo_depassement.get() / 100.f);
        if (refaire) {
            const Point p = memorise_xy();
            aller(p.x, p.y, z0);
            const Point n = buse_au_rond_nominale;
            const Bornes b = bornes({ n.x - jeu_xy, n.y - jeu_xy }, { n.x + jeu_xy, n.y + jeu_xy }, e7_buse_z_min, false);
            for (;;) {
                if (attendre(Etape::calage_xy, &b) != Reponse::valider) {
                    return Calage::arret;
                }
                const Point v { current_position.x, current_position.y };
                if (plausible(v)) {
                    buse_rond = v;
                    xy_cale = true;
                    od3d_store().od3d_stylo_xy.set(std::array<int16_t, 2> { int16_t(std::lround(v.x * 100)), int16_t(std::lround(v.y * 100)) });
                    break;
                }
                if (attendre(Etape::refus_rond) != Reponse::valider) {
                    return Calage::arret;
                }
            }
        }
        if (!atteinte_ok()) {
            return Calage::arret;
        }

        // E8 : buse revenue à la hauteur de départ, puis pointe au-dessus de la poche
        const Point q { buse_rond.x + point_calage_z.x, buse_rond.y + point_calage_z.y };
        aller(q.x, q.y, z0);
        const Bornes b = bornes(q, q, e8_buse_z_min, true);
        const Reponse r = attendre(Etape::calage_z, &b);
        if (r == Reponse::arret) {
            return Calage::arret;
        }
        const float d = current_position.z;
        const float requis = degagement_requis(entree.boite);
        Etape refus = Etape::aucune;
        if (r == Reponse::trop_bas || d < depassement_min) {
            refus = Etape::refus_court; // R7
        } else if (d > depassement_max) {
            refus = Etape::refus_long; // R9
        } else if (d < requis) {
            st_valeurs[0] = int16_t(d);
            st_valeurs[1] = int16_t(std::ceil(requis));
            refus = Etape::refus_degagement; // R8
        }
        if (refus != Etape::aucune) {
            return attendre(refus) == Reponse::valider ? Calage::e6 : Calage::arret;
        }
        depassement = d;
        od3d_store().od3d_stylo_depassement.set(uint16_t(std::lround(d * 100)));
        return Calage::ok;
    }

    /// Fichier en mm de la feuille : logique = natif + décalages (la compensation de la dilatation de la buse de
    /// native_logical_offset() comprise) ; butées logicielles réduites à la boîte du dessin et à l'appui maximal. Le
    /// haut reste celui de la machine : monter n'est jamais dangereux, et la pause de Prusa descend le plateau de 50 mm
    void poser_dessin() {
        const Decalages d = decalages(buse_rond, depassement);
        const Rect b = butees(entree, d);
        aller(b.x0, b.y0, z_natif(d, z_contact + survol));
        const xyz_pos_t avant = native_logical_offset();
        position_shift.x += d.x - avant.x;
        position_shift.y += d.y - avant.y;
        position_shift.z += d.z - avant.z;
        update_workspace_offset(X_AXIS);
        update_workspace_offset(Y_AXIS);
        update_workspace_offset(Z_AXIS);
        soft_endstop.min.x = b.x0;
        soft_endstop.max.x = b.x1;
        soft_endstop.min.y = b.y0;
        soft_endstop.max.y = b.y1;
        soft_endstop.min.z = z_natif(d, z_fichier_min);
        soft_endstops_enabled = true;
        feedrate_percentage = 100;
        GcodeSuite::set_relative_mode(false); // G90 implicite (contrat)
        z_cale = true;
    }

    void restaurer() {
        if (!actif) {
            return;
        }
        actif = false;
        if (sauve.pose) {
            sauve.pose = false;
            soft_endstop = sauve.butees;
            soft_endstops_enabled = sauve.butees_actives;
            position_shift = sauve.decalage;
            update_workspace_offset(X_AXIS);
            update_workspace_offset(Y_AXIS);
            update_workspace_offset(Z_AXIS);
            feedrate_percentage = sauve.vitesse_pct;
            user_planner_settings_t s = planner.user_settings;
            s.max_feedrate_mm_s[X_AXIS] = sauve.vitesses_max.x;
            s.max_feedrate_mm_s[Y_AXIS] = sauve.vitesses_max.y;
            s.max_feedrate_mm_s[Z_AXIS] = sauve.vitesses_max.z;
            s.acceleration = sauve.accel;
            s.travel_acceleration = sauve.accel_trajet;
            planner.apply_settings(s);
            set_z_fade_height(sauve.fondu, false);
            set_bed_leveling_enabled(sauve.nivellement);
            if (sauve.crash_actif && crash_s.get_state() == Crash_s::PRINTING) {
                crash_s.activate();
            }
        }
        blanc = xy_cale = z_cale = false;
        st_blanc = false;
        maj_sans_reprise();
    }

} // namespace

// ---- Interface ----

Vue vue() {
    return { st_etape, st_stylo, st_stylos, st_blanc, { st_valeurs[0], st_valeurs[1], st_valeurs[2], st_valeurs[3] } };
}

const char *nom() {
    return st_nom;
}

void demander(Demande d, int16_t centiemes) {
    st_demande = uint32_t(d) << 16 | uint16_t(centiemes);
}

// ---- Codes M ----

void m2020(const Entree &e) {
    if (actif) {
        return; // un seul M2020 par fichier
    }
    entree = e;
    actif = true;
    blanc = xy_cale = z_cale = false;
    st_blanc = false;
    st_stylo = 0;
    st_stylos = e.stylos;
    thermalManager.disable_all_heaters();
    maj_sans_reprise();

    // Raccourci « plusieurs feuilles » : origine Z connue et maillage d'une séance stylo, toujours dans Marlin
    const bool xy_connus = !axes_need_homing(_BV(X_AXIS) | _BV(Y_AXIS), AxisHomeLevel::full);
    const bool raccourci = !axes_need_homing(_BV(Z_AXIS), AxisHomeLevel::full) && maillage_stylo
        && empreinte(&ubl.z_values[0][0], points) == maillage_empreinte;
    if (!raccourci || !xy_connus || monte_) {
        if (attendre(Etape::retirer) != Reponse::valider) { // E1
            return;
        }
        set_monte(false);
    }
    if (!refroidir()) { // E2
        return;
    }
    if (raccourci && xy_connus) {
        preparer();
        return;
    }
    if (raccourci) {
        do_blocking_move_to_z(z_echange, vitesse_z); // base et feuille restent : plateau baissé avant l'origine X/Y
    } else if (attendre(Etape::vider) != Reponse::valider) { // E3 : Z se palpe en (240 ; 10)
        return;
    } else {
        maillage_stylo = false;
    }
    // Rien d'imbriqué : origine et palpage en file d'injection, avant les lignes du fichier ; M2020 S2 suit (E4)
    st_etape = Etape::mesure;
    if (!(raccourci ? marlin_server::inject(GCodeLiteral { gcode_origine_xy }) : marlin_server::inject(GCodeLiteral { gcode_mesure }))) {
        marlin_server::print_abort(); // file d'injection pleine
    }
}

void m2020_suite() {
    if (actif && st_etape == Etape::mesure) {
        preparer();
    }
}

void m2021(uint8_t stylo, uint8_t stylos, const char *n) {
    if (!actif || !sauve.pose) {
        return; // sans M2020 réussi : rien
    }
    strlcpy(st_nom, n, sizeof(st_nom));
    st_stylo = stylo;
    st_stylos = stylos;
    soft_endstop = sauve.butees; // nos trajets sortent de la boîte du dessin
    probe_offset.z = 0; // Live Z remis à 0 à chaque stylo, comme Prusa à chaque impression
    marlin_vars().z_offset = 0;
    aller(echange.x, echange.y, z_echange);
    if (monte_ && !blanc && attendre(Etape::retirer_n) == Reponse::valider) { // E10 : stylo précédent
        set_monte(false);
    }
    for (;;) {
        if (arret()) {
            return;
        }
        aller(echange.x, echange.y, z_echange); // retour d'un refus : la pointe se règle à l'échange
        const Reponse r = attendre(Etape::monter); // E6
        if (r == Reponse::arret) {
            return;
        }
        if (blanc || r == Reponse::second) {
            if (!blanc) { // essai à blanc : comme un stylo qui dépasse de 20 mm, au calage mémorisé
                blanc = true;
                st_blanc = true;
                buse_rond = memorise_xy();
                depassement = depassement_essai;
            }
            if (!atteinte_ok()) {
                return;
            }
            break;
        }
        set_monte(true);
        const Calage c = caler();
        if (c == Calage::arret) {
            return;
        }
        if (c == Calage::ok) {
            break;
        }
    }
    poser_dessin(); // pointe à 14 mm au-dessus du coin (xmin ; ymin), retour au fichier
    st_etape = Etape::aucune;
}

void m2022() {
    if (!actif) {
        return;
    }
    if (sauve.pose) {
        soft_endstop = sauve.butees;
        aller(echange.x, echange.y, z_echange);
    }
    restaurer();
    if (monte_ && attendre(Etape::fin) == Reponse::valider) { // E11
        set_monte(false);
    }
    st_etape = Etape::aucune;
}

// ---- Crochets ----

void step() {
    static bool lu = false;
    if (!lu) { // od3d_store est lu au démarrage, avant les tâches
        lu = true;
        set_monte(od3d_store().od3d_stylo_monte.get());
    }
    if (actif && (Temperature::degTargetHotend(0) > 0 || Temperature::degTargetBed() > 0)) {
        thermalManager.disable_all_heaters(); // seule action thermique : couper
    }
    if (actif && z_cale) {
        soft_endstops_enabled = true; // un M211 S0 du fichier ne lève pas les butées du dessin
    }
    // E12 : stylo peut-être monté, plus d'impression
    if (actif || !monte_ || marlin_server::is_printing()) {
        return;
    }
    if (st_etape != Etape::monte) {
        st_demande = 0;
        st_etape = Etape::monte;
    } else if (Demande(st_demande.exchange(0) >> 16) == Demande::valider) {
        set_monte(false);
        st_etape = Etape::aucune;
    }
}

void on_print_start(bool stylo) {
    restaurer();
    fichier_stylo = stylo;
    if (!stylo) {
        maillage_stylo = false; // une impression normale palpe son plateau
    }
}

void on_print_end() {
    restaurer();
    fichier_stylo = false;
    st_etape = Etape::aucune; // E12 ensuite si un stylo est monté (step)
}

bool fichier() {
    return fichier_stylo;
}

bool refuse_origine() {
    if (!monte_) {
        return false;
    }
    SERIAL_ECHOLNPGM("pen mounted: homing refused");
    if (marlin_server::is_printing() && !marlin_server::aborting_or_aborted()) {
        marlin_server::print_abort();
    }
    return true;
}

void avant_parcage() {
    if (!actif || !z_cale || axes_need_homing(_BV(Z_AXIS))) {
        return;
    }
    const float z = depassement + papier + survol;
    if (current_position.z < z) {
        do_blocking_move_to_z(z, vitesse_z);
    }
}

float degagement_reprise(float prusa) {
    return actif && z_cale ? survol : prusa;
}

} // namespace od3d::stylo
