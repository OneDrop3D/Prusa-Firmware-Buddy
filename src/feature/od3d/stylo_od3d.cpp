/// @file
#include "stylo_od3d.hpp"
#include "calib_assistant_od3d.hpp"
#include "mesh_memory_od3d.hpp"
#include "stylo_math_od3d.hpp"
#include "sleep_od3d.hpp"
#include "store_od3d.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include <buddy/door_sensor.hpp>
#include <common/marlin_server.hpp>
#include <common/marlin_vars.hpp>
#include <config_store/store_instance.hpp>
#include <core/serial.h>
#include <feature/bedlevel/bedlevel.h>
#include <feature/gcode_exception/gcode_exception.hpp>
#include <feature/prusa/crash_recovery.hpp>
#include <gcode/gcode.h>
#include <gcode/inject_queue_actions.hpp>
#include <heap.h>
#include <loadcell.hpp>
#include <Marlin.h>
#include <timing.h>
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
    std::atomic<uint32_t> st_demande = 0; ///< stylo_math::paquet_demande : étape montrée, demande, centièmes
    std::atomic<uint32_t> st_vu = 0; ///< A2 : ticks_ms() de la dernière confirmation de l'écran que le décompte est affiché

    /// La demande en attente, si elle a été faite pour l'étape affichée maintenant (relecture R1) ; vide sinon
    DemandeLue prendre_demande() {
        return lire_demande(st_demande.exchange(0), uint8_t(st_etape.load()));
    }
    /// Pareil sans la prendre
    Demande voir_demande() {
        return Demande(lire_demande(st_demande.load(), uint8_t(st_etape.load())).demande);
    }
    char st_nom[nom_max + 1] = ""; ///< écrit avant st_etape, qui le publie
    std::atomic<uint32_t> st_couleur = sans_couleur;
    std::atomic<float> st_appui = 0; ///< réglage fin de l'appui du stylo en cours [mm] (phase 2)
    std::atomic<bool> monte_ = false; ///< copie de od3d_stylo_monte, lue sans verrou (origine refusée)
    std::atomic<int16_t> st_force = 0; ///< [g], pendant les calages
    std::atomic<bool> st_bouge = false; ///< un pas à la main en cours : les boutons du plateau attendent
    std::atomic<uint8_t> st_bouts = 0; ///< touches au bout de leur course (Vue::bouts)
    float souplesse = NAN; ///< stylo en cours : mm du premier contact à la pression visée (calage Z par le capteur)
    std::atomic<uint8_t> st_pression = pression_defaut_g; ///< pression visée du stylo en cours [g] (M2021 Q, ou le réglage)
    std::atomic<Mode> st_mode = Mode::capteur; ///< T170 : calage du travail en cours, remis au capteur par chaque M2020
    std::atomic<bool> porte_stylo_ = false; ///< copie de od3d_porte_stylo (crochets de Prusa)
    std::atomic<int8_t> declare = -1; ///< « Porte-stylo monté » réglé à l'écran : 0 ou 1 ; -1 : rien à prendre
    std::atomic<bool> vis_ = true; ///< T179 : copie de od3d_stylo_vis ; la règle de la porte ne vaut que porte-stylo et vis montés (vis_montee)
    std::atomic<bool> refus_porte = false; ///< origine refusée porte fermée, vis du stylo montée : le dire (hors impression)
    std::atomic<bool> arret_porte = false; ///< STY-03 : tracé arrêté net, porte fermée ; le dire (hors impression)
    std::atomic<bool> arret_choc = false; ///< STY-06 : tracé arrêté par un choc ; le dire (hors impression)
    std::atomic<bool> arret_muet = false; ///< audit du 22/12, n° 50 : tracé arrêté, cellule muette ; le dire (hors impression)
    std::atomic<bool> arret_voulu = false; ///< STYLO-3 : arrêt demandé en mode stylo (écran du guide, Garde) ; refait par step()
    std::atomic<bool> arret_vis = false; ///< T179 : impression 3D arrêtée, vis du stylo pas retirée en 10 min ; le dire (hors impression)
    std::atomic<bool> refus_impression = false; ///< STY-10, B1 : impression 3D refusée, porte-stylo monté ; le dire (hors impression)

    // ---- Séance (fil de Marlin) ----

    std::atomic<bool> actif = false; ///< de M2020 à restaurer() (lu aussi par l'interface : reprise_attend_porte)
    std::atomic<bool> fichier_stylo = false; ///< de PrintInit à la fin de l'impression (lu aussi par l'interface)
    std::atomic<bool> st_trace = false; ///< le fichier trace : décalages du stylo en cours posés, guide fini (Appui − / +)
    bool blanc = false; ///< essai à blanc
    bool xy_cale = false; ///< calage X/Y fait pendant cette séance : E7b le propose
    bool z_cale = false; ///< décalages du dessin posés : la hauteur de survol est connue
    bool moteurs_tenus = false;
    bool en_code_m = false; ///< dans M2020 à M2022 : porte fermée, nos trajets attendent (pas de pause de Prusa)
    bool controle_depart = false; ///< impression qui commence : stylo monté (STY-13), ou porte-stylo monté et impressions 3D coupées (STY-10, B1) : refusée
    bool impression_3d = true; ///< B1 : « Impressions 3D avec le porte-stylo », lu au départ de chaque impression
    bool bride = false; ///< butée avant relevée porte fermée (y_avant, butees_avant : ce qu'il y avait avant)
    float y_avant = 0;
    bool butees_avant = true;
    float fin_y = INFINITY; ///< T172 : but en Y (natif) du dernier mouvement passé par apply_motion_limits, en cours de découpe
    bool origine_impression = false; ///< T171 : l'origine mise en file par M2020 est partie (refuse_origine l'a laissée passer)
    Entree entree {};
    Point point_z {}; ///< T176 : point de calage de la hauteur sur la feuille du stylo en cours (M2021 X Y)
    LieuZ lieu_z = LieuZ::poche; ///< T176 : où se cale la hauteur de ce stylo, par le capteur
    Point buse_rond {}; ///< buse quand la pointe est au centre du rond
    float depassement = 0; ///< Z natif de la buse, pointe sur la tôle
    bool maillage_stylo = false; ///< maillage de Marlin décalé par une séance stylo (raccourci « plusieurs feuilles »)
    uint32_t maillage_empreinte = 0;
    Rect zone_mesuree {}; ///< zone de la pointe (zone_pointe) de la dernière mesure : le raccourci reste dedans
    Axe mesure_x {}, mesure_y {}; ///< points majeurs palpés (stylo_math::choisir)
    uint8_t point_suivant = 0;
    bool mesure_complete = false; ///< tous les points palpés (ou raccourci) : M2020 S2 peut décaler le maillage (STY-08)

    /// Une colonne de points majeurs par code, la ligne en paramètre : 2 mm autour du point, palpé seul, maillage gardé
    /// (C) ; puis le point suivant. X des points majeurs de la CORE One, vérifiés ci-dessous
    constexpr std::array<float, majeurs_n> colonne_x { 14.3f, 51.2f, 88.1f, 125.f, 161.9f, 198.8f, 235.7f };
    constexpr ConstexprString palper_colonne[majeurs_n] {
        "G29 P1 C X13.3 W2 Y%f H2\nM2020 S3",
        "G29 P1 C X50.2 W2 Y%f H2\nM2020 S3",
        "G29 P1 C X87.1 W2 Y%f H2\nM2020 S3",
        "G29 P1 C X124 W2 Y%f H2\nM2020 S3",
        "G29 P1 C X160.9 W2 Y%f H2\nM2020 S3",
        "G29 P1 C X197.8 W2 Y%f H2\nM2020 S3",
        "G29 P1 C X234.7 W2 Y%f H2\nM2020 S3",
    };
    constexpr bool colonnes_justes() {
        for (uint8_t k = 0; k < majeurs_n; ++k) {
            const float x = MESH_MIN_X + (GRID_BORDER + GRID_MAJOR_STEP * k) * (MESH_X_DIST);
            if (x - colonne_x[k] > 0.05f || colonne_x[k] - x > 0.05f) {
                return false;
            }
        }
        return true;
    }
    static_assert(GRID_MAJOR_POINTS_X == majeurs_n && GRID_MAJOR_POINTS_Y == majeurs_n && colonnes_justes(), "points majeurs du maillage de la CORE One");

    std::array<float, majeurs_n> lignes_y() {
        std::array<float, majeurs_n> y {};
        for (uint8_t k = 0; k < majeurs_n; ++k) {
            y[k] = unified_bed_leveling::mesh_index_to_ypos(GRID_BORDER + GRID_MAJOR_STEP * k);
        }
        return y;
    }

    /// Ce que le mode change, noté par preparer() et remis par restaurer()
    struct Sauve {
        bool pose;
        axis_limits_t butees;
        bool butees_actives;
        xyz_pos_t decalage;
        xyz_feedrate_t vitesses_max; ///< M203 X Y Z
        uint32_t accels_max[2]; ///< M201 X Y (T187d)
        float accel, accel_trajet; ///< M204 P T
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

    /// Où les pas de l'écran peuvent amener la buse (natif) ; un pas vers la pointe est un mouvement surveillé
    struct Bornes {
        xyz_pos_t min, max;
        bool refus_bas; ///< descendre sous min.z : R7
        bool contact = false; ///< un contact a été senti : la limite seule arrête (T184 : à la même vitesse qu'avant lui)

        /// Vue::bouts ; refus_bas : le bas répond « pas assez long » (R7), la touche reste allumée
        uint8_t bouts() const {
            constexpr float eps = 0.001f;
            const xyz_pos_t p = current_position.xyz();
            return uint8_t((p.y >= max.y - eps) | (p.x <= min.x + eps) << 1 | (p.x >= max.x - eps) << 2 | (p.y <= min.y + eps) << 3
                | (!refus_bas && p.z <= min.z + eps) << 4 | (p.z >= max.z - eps) << 5);
        }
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

    /// T179 : la vis du stylo (tête Ø 19, 32 mm) touche la vitre quand la tête est devant ; le porte-stylo seul ne touche
    /// ni à droite ni la porte. Vraie dès qu'un stylo est monté (sa vis serrée), fausse quand l'utilisateur confirme
    /// l'avoir retirée (fin d'un dessin, « Retirez la vis du stylo. » avant une impression 3D, porte-stylo retiré)
    void set_vis(bool montee) {
        if (od3d_store().od3d_stylo_vis.get() != montee) {
            od3d_store().od3d_stylo_vis.set(montee);
        }
        vis_ = montee;
    }

    void set_monte(bool monte) {
        if (od3d_store().od3d_stylo_monte.get() != monte) {
            od3d_store().od3d_stylo_monte.set(monte);
        }
        monte_ = monte;
        if (monte) {
            set_vis(true); // T179 : un stylo se tient par sa vis ; la retirer ne se déduit jamais, l'utilisateur le dit
        }
        if (monte != moteurs_tenus) {
            moteurs_tenus = monte;
            od3d::sleep::hold_motors(monte); // stylo monté : X et Y ne se coupent jamais (ni Prusa ni la veille)
        }
        maj_sans_reprise();
    }

    int16_t degres(float t) {
        return std::isfinite(t) ? int16_t(std::lround(t)) : 0;
    }

    using buddy::DoorSensor;

    FiltrePorte filtre_porte; ///< R8 : fil de Marlin seulement (step, nos attentes, crochets de G28, motion, print_resume)
    static_assert(uint8_t(DoorSensor::State::door_closed) == porte_fermee_lue, "stylo_math::FiltrePorte");

    /// L'état de la porte pour les protections (C6 : « fermée » dès la première lecture, « ouverte » stable 30 ms)
    DoorSensor::State porte() {
        return DoorSensor::State(filtre_porte.lire(uint8_t(buddy::door_sensor().state()), ticks_ms()));
    }

    /// Pour l'arrêt net seulement (STY-03, STY-09) : « fermée » lue sans interruption depuis 30 ms (R8 : une lecture
    /// parasite n'arrête pas le tracé ; la butée et les attentes, elles, la prennent tout de suite)
    bool porte_fermee_stable() {
        return porte() == DoorSensor::State::door_closed && filtre_porte.fermee_stable;
    }

    /// 19/12 : la masse de la tête change, et l'input shaper avec elle (pen_holder_math_od3d.hpp)
    void changer_shaper() {
        auto &config = config_store();
        constexpr size_t test = size_t(calib_registry::Test::input_shaper);
        const pen_holder::Shaper avant { .x = config.input_shaper_axis_x_config.get(), .y = config.input_shaper_axis_y_config.get(), .calib = calib_assistant::stored_record(test), .known = true };
        const pen_holder::Shaper apres = pen_holder::swapped(avant, od3d_store().od3d_shaper_holder.get());
        od3d_store().od3d_shaper_holder.set(avant);
        calib_assistant::store_record(test, apres.calib);
        if (apres.x != avant.x || apres.y != avant.y) {
            config.input_shaper_axis_x_config.set(apres.x);
            config.input_shaper_axis_y_config.set(apres.y);
            if (planner.processing()) {
                (void)marlin_server::inject(GCodeLiteral { "M9200" }); // relu une fois les mouvements finis
            } else {
                input_shaper::init(); // comme M9200
            }
        }
    }

    void set_porte_stylo(bool monte) {
        if (od3d_store().od3d_porte_stylo.get() != monte) {
            od3d_store().od3d_porte_stylo.set(monte);
            changer_shaper();
            if (monte) {
                set_vis(true); // remonté, peut-être avec sa vis : la question est posée une fois (audit du 22/12, n° 49)
            }
        }
        porte_stylo_ = monte;
        if (!monte) {
            set_vis(false); // T179 : le porte-stylo retiré emporte la vis
            od3d_store().od3d_stylo_doigt.set(false); // C1 : remonté, peut-être une autre pièce : le test du doigt est refait
        }
    }

    /// T179 : la règle de la porte (butée avant, origine refusée ou attendue porte fermée, pas de reprise porte fermée)
    /// hors du mode stylo ne vaut que si la vis du stylo est encore là ; en mode stylo (actif), toujours (T171, T172)
    bool vis_montee() {
        return porte_stylo_ && vis_;
    }

    /// Bord de la zone avant (Y natif de la buse) : porte fermée, en mode stylo ou vis du stylo montée (T179), la buse ne va
    /// pas plus près
    constexpr float y_porte = Y_MIN_POS + zone_avant_porte;

    /// Porte fermée, porte-stylo monté : butée logicielle avant relevée à y_porte, pour tout ce qui bouge axes connus
    /// (parcages de Prusa compris) ; ce qu'il y avait avant est gardé (y_avant, butees_avant)
    void brider() {
        if (!bride) {
            butees_avant = soft_endstops_enabled;
        }
        if (soft_endstop.min.y < y_porte) {
            y_avant = soft_endstop.min.y;
            soft_endstop.min.y = y_porte;
        }
        bride = true;
        soft_endstops_enabled = true;
    }

    /// Porte ouverte : la butée avant tombe ; celles du dessin restent (step() : un M211 S0 du fichier ne les lève pas)
    void debrider() {
        if (!bride) {
            return;
        }
        if (soft_endstop.min.y == y_porte) {
            soft_endstop.min.y = y_avant;
        }
        soft_endstops_enabled = butees_avant || (actif && z_cale);
        bride = false;
    }

    /// Les messages montrés hors impression (step) : un refus ou un arrêt, et ce qu'il reste à faire
    bool hors_impression(Etape e) {
        switch (e) {
        case Etape::arret_porte:
        case Etape::arret_choc:
        case Etape::arret_capteur:
        case Etape::arret_vis:
        case Etape::monte:
        case Etape::porte_stylo:
        case Etape::refus_impression:
            return true;
        default:
            return false;
        }
    }

    /// Montre e ; une demande faite pour l'étape d'avant ne compte pas (relecture R1)
    void montrer(Etape e) {
        if (st_etape != e) {
            st_demande = 0;
            st_etape = e;
        }
    }

    /// T171, T172 et nos trajets (mode stylo) : montre e porte fermée. Porte ouverte, « Départ dans 3 s » (T175 : la main
    /// est encore à la porte, rien ne part à l'instant où elle s'ouvre) ; refermée pendant le décompte, on recommence (une
    /// porte qui rebondit ne relance rien). A2 : le décompte ne compte que tant que l'écran confirme qu'il l'affiche
    /// (decompte_visible) ; « Annuler » pendant le décompte, ou « Arrêter » pressé sur e ou sur « Porte ouverte.
    /// Reprendre ? » (l'écran l'envoie avant sa question « Êtes-vous sûr ? »), retiennent le départ : plus rien ne part
    /// avant « Reprendre », appuyé à l'écran porte ouverte, même si la porte se referme entre-temps. Jamais l'étape d'avant
    /// (mesure comprise) pendant l'attente. Puis la butée avant tombe tout de suite (step() ne l'a peut-être pas encore vue
    /// ouverte : elle rognerait le mouvement qui suit). Fil de Marlin, dans un G-code (idle() y traite l'arrêt). Capteur
    /// absent : compté ouvert, comme avant. false : arrêt pendant l'attente
    bool attendre_porte(Etape e) {
        const Etape avant = st_etape;
        const int16_t v0 = st_valeurs[0]; // STYLO-4 : le décompte l'écrit, et le texte de l'étape d'avant en dépend (placer_rond, auto_z)
        uint32_t ouverte = 0; // décompte affiché et porte ouverte depuis, 0 : pas commencé
        bool tenu = false; // départ retenu : rien ne part avant « Reprendre »
        st_vu = 0; // seul compte un décompte affiché pendant cette attente
        for (;;) {
            // La demande est lue pour l'étape montrée au tour d'avant, avant d'en montrer une autre (montrer() l'effacerait)
            const Etape montree = st_etape;
            const Demande d = Demande(prendre_demande().demande);
            if (d == Demande::second || (d == Demande::valider && montree == Etape::decompte)) {
                tenu = true; // « Arrêter » (A2), ou « Annuler » pendant le décompte
            } else if (d == Demande::valider && montree == Etape::retenu && porte() != DoorSensor::State::door_closed) {
                break; // « Reprendre »
            }
            if (porte() == DoorSensor::State::door_closed) {
                ouverte = 0;
                st_vu = 0; // la confirmation d'un décompte d'avant ne vaut pas pour le suivant
                montrer(e);
            } else if (tenu) {
                montrer(Etape::retenu);
            } else if (!decompte_visible(st_vu, ticks_ms())) {
                ouverte = 0; // A2 : pas (ou plus) à l'écran : rien ne compte, il repartira de 3 s
                st_valeurs[0] = secondes_restantes(porte_decompte_ms);
                montrer(Etape::decompte);
            } else {
                if (!ouverte) {
                    ouverte = ticks_ms() | 1;
                }
                const int32_t reste = int32_t(porte_decompte_ms) - ticks_diff(ticks_ms(), ouverte);
                if (reste <= 0 && decompte_frais(st_vu, ticks_ms())) {
                    break; // R-a : l'écran montrait le décompte il y a moins de 150 ms
                }
                st_valeurs[0] = std::max<int16_t>(1, secondes_restantes(reste)); // « 1 s » le temps de la confirmation suivante
                montrer(Etape::decompte);
            }
            idle(true);
            if (arret()) {
                st_valeurs[0] = v0; // avant l'étape : l'écran lit depuis un autre fil
                st_etape = avant;
                return false;
            }
        }
        debrider();
        st_valeurs[0] = v0;
        st_etape = avant;
        return true;
    }

    /// Porte fermée pendant le travail : « Rouvrez la porte », rien ne bouge avant ; false : arrêt
    bool porte_ouverte() {
        return porte() != DoorSensor::State::door_closed || attendre_porte(Etape::porte_fermee);
    }

    /// Un G-code de l'impression peut s'exécuter, et idle() y traite l'arrêt : Printing ; Finishing_WaitIdle (le fichier
    /// est lu jusqu'au bout, la file de 8 commandes s'exécute encore : la fin d'un tracé, ou tout un petit fichier, M2020
    /// et l'origine compris) ; Pausing_Begin (la pause ne prend qu'entre deux G-codes). Jamais les états où la boucle de
    /// Prusa bouge elle-même (parcage, reprise) : idle() n'y traite pas l'arrêt, une attente y serait sans issue
    bool en_gcode() {
        const marlin_server::State s = marlin_vars().print_state.get();
        return s == marlin_server::State::Printing || s == marlin_server::State::Finishing_WaitIdle || s == marlin_server::State::Pausing_Begin;
    }

    /// STY-03 : arrêt net (le planificateur vidé tout de suite : une pause finirait les blocs en file), puis l'arrêt de
    /// Prusa ; la position est perdue (X/Y sans origine), donc ni nouvelle origine ni parcage ; seule la levée du plateau
    /// de l'arrêt a lieu ; puis « Porte fermée : tracé arrêté. Retirez le stylo. »
    void arreter_porte() {
        if (!arret_porte) {
            SERIAL_ECHOLNPGM("pen mode: door closed while moving, stop");
        }
        arret_porte = true;
        planner.quick_stop();
        marlin_server::print_abort(); // sans effet pendant une pause en cours : refait à chaque tour, jusqu'à « En pause »
    }

    /// T172 : le plus petit Y natif de tout ce qui est déjà parti. La file du planificateur, relue depuis sa tête
    /// (stylo_math::y_min_file) : elle tient tout le chemin pas encore fait, car PreciseStepping ne libère un bloc
    /// qu'en commençant le suivant. Blocs en X, Y, Z cartésiens (msteps, direction_bits : _populate_block), Y natif =
    /// Y machine (to_machine_pos ne change que X et Z). Lecture dans le fil de Marlin, comme lookahead_od3d : lui seul
    /// écrit les blocs et head ; l'interruption ne fait qu'avancer tail, lu d'abord : un bloc fini relu en trop ne peut que
    /// baisser le résultat. Puis le reste du mouvement en cours de découpe, de la tête de file à fin_y
    float y_en_vol() {
        const uint8_t tail = Planner::block_buffer_tail;
        const uint8_t head = Planner::block_buffer_head;
        const uint8_t n = uint8_t(head - tail) & (BLOCK_BUFFER_SIZE - 1);
        const float y = y_min_file(Planner::position_float.y, n, [&](uint8_t k) {
            block_t &b = Planner::block_buffer[uint8_t(head - 1 - k) & (BLOCK_BUFFER_SIZE - 1)];
            if (b.flag.sync_position) {
                return 0.f; // ne bouge pas (et msteps n'y est pas : sync_step_position)
            }
            const float d = float(b.msteps.y) * Planner::mm_per_mstep[Y_AXIS];
            return TEST(b.direction_bits, Y_AXIS) ? -d : d;
        });
        return std::min(y, fin_y); // NaN gardé : std::min rend son premier argument
    }
    static_assert((BLOCK_BUFFER_SIZE & (BLOCK_BUFFER_SIZE - 1)) == 0 && BLOCK_BUFFER_SIZE <= 128, "index de la file sur 8 bits, masque");

    /// STY-03, STY-09, T172 : mode stylo, impression en cours, porte fermée : faut-il arrêter net ?
    bool doit_arreter() {
        if (st_etape == Etape::mesure) {
            // STY-09 : origine et mesure du plateau, même entre deux mouvements. A1 : seulement une fois l'origine partie ;
            // avant, rien ne bouge et l'origine attendra la porte (refuse_origine) : arrêter là perdait le travail
            return origine_impression || planner.busy();
        }
        if (en_code_m || !st_trace) {
            return planner.busy(); // nos codes M : nos trajets attendent la porte avant de partir ; en route, arrêt
        }
        const marlin_server::State s = marlin_vars().print_state.get();
        if (!en_gcode() && (s < marlin_server::State::Pausing_WaitIdle || s > marlin_server::State::Paused)) {
            return true; // reprise : les trajets de Prusa n'attendent pas (le stylo se poserait ailleurs) ; le reste aussi
        }
        return decider_porte(y_en_vol(), NAN, y_porte) == Porte::arreter; // T172 : seulement si c'est parti dans la zone
    }

    /// Z d'abord s'il monte, puis X/Y, puis Z s'il descend ; jamais porte fermée
    void aller(float x, float y, float z) {
        if (!porte_ouverte()) {
            return;
        }
        plan_park_move_to(x, y, z, vitesse_xy, vitesse_z, Segmented::yes);
        planner.synchronize();
    }

    // ---- Capteur de force (F1b, §5 du plan du 11/12) : notre zéro et nos limites, la cellule de Prusa n'est que lue ----

    /// Brut de la cellule, pointe en l'air à une hauteur sûre, pris au début de chaque calage (zero_en_l_air) et jamais
    /// remplacé par la tare d'un pas : la force montrée et la limite de 250 g partent de lui (§5, T1)
    int32_t zero_air = 0;

    /// Moyenne de n échantillons frais de la cellule (bruts)
    int32_t brut(uint8_t n) {
        int64_t somme = 0;
        for (uint8_t i = 0; i < n; ++i) {
            loadcell.WaitBarrier();
            somme += loadcell.get_raw_value();
        }
        return int32_t(somme / n);
    }

    /// Un échantillon frais arrive-t-il ? brut() l'attendrait sans fin : cellule morte, seul « Arrêter » répondait
    /// (audit du 22/12, n° 50)
    bool cellule_repond() {
        const uint32_t t = loadcell.GetLastSampleTimeUs(), debut = ticks_ms();
        while (loadcell.GetLastSampleTimeUs() == t) {
            if (arret() || ticks_diff(ticks_ms(), debut) > 200) {
                return false;
            }
            idle(true);
        }
        return true;
    }

    float bruit_g = 0; ///< écart-type de la cellule au zéro en l'air [g] (§5 bis)

    /// §5 bis : moyenne et bruit sur ms, pointe en l'air, tête immobile
    /// false : capteur muet (cellule_vivante) ; la cellule en haute précision comme pendant les palpages de Prusa
    Vie vie = Vie::vivante; ///< le dernier zéro : la cellule, et pourquoi elle a été écartée (montré, et sur le port série)
    uint32_t vie_n = 0; ///< échantillons lus au dernier zéro
    uint32_t vie_ms = 0; ///< durée de ce zéro [ms]

    bool zero_en_l_air(uint32_t ms = zero_ms) {
        Loadcell::HighPrecisionEnabler precision(loadcell);
        // La voie se pose (le multiplexeur ne bascule plus vers le capteur de filament) : les premiers échantillons sont jetés
        const uint32_t pose = ticks_ms() + pose_voie_ms;
        while (ticks_diff(pose, ticks_ms()) > 0 && !arret()) {
            idle(true);
        }
        // Chaque échantillon frais une fois, à sa cadence (sans attente bloquante : une cellule muette ne fige pas le guide)
        Serie s;
        uint32_t t = loadcell.GetLastSampleTimeUs();
        const uint32_t t0 = t, fin = ticks_ms() + ms;
        while (ticks_diff(fin, ticks_ms()) > 0 && !arret()) {
            const uint32_t u = loadcell.GetLastSampleTimeUs();
            if (u == t) {
                idle(true);
                continue;
            }
            t = u;
            s.ajouter(loadcell.get_raw_value());
        }
        zero_air = s.n ? int32_t(std::lround(s.moyenne)) : loadcell.get_raw_value();
        bruit_g = s.ecart_type() * std::abs(loadcell.GetScale());
        st_force = 0;
        vie = vie_cellule(s.n, s.ecart_type(), t - t0, ms);
        vie_n = s.n;
        vie_ms = ms;
        if (vie != Vie::vivante) {
            SERIAL_ECHOLNPAIR("pen sensor refused: ", vie == Vie::figee ? "frozen value" : "few samples", ", samples ", s.n, " in ms ", ms, ", span us ", t - t0, ", sigma raw ", s.ecart_type());
        }
        return vie == Vie::vivante;
    }

    /// Force sur la pointe [g] depuis un zéro brut (la cellule donne une charge négative quand la buse appuie)
    float en_g(int32_t b, int32_t zero) {
        return -Loadcell::get_tared_z_load(b, loadcell.GetScale(), float(zero));
    }

    /// Force absolue sur la pointe [g], depuis le zéro en l'air : c'est elle que l'écran montre, toujours
    float force(int32_t b) {
        const float f = en_g(b, zero_air);
        st_force = int16_t(std::clamp(f, -9999.f, 9999.f));
        return f;
    }

    /// §5, T4 : relève la pointe de mm, si la tête peut encore bouger (à l'arrêt, l'arrêt de Prusa lève lui-même)
    void relever(float mm) {
        if (!planner.draining() && !marlin_server::aborting_or_aborted()) {
            do_blocking_move_to_z(current_position.z + mm, vitesse_z);
        }
    }

    enum class Sonde : uint8_t {
        contact, ///< le but du palpage (la pression, ou le contact d'un toucher)
        vide, ///< la course est au bout sans but : rien senti où on l'attendait
        main, ///< « À la main » demandé
        arret,
        pression, ///< contact, mais la pression visée pas atteinte dans pression_course_max
        trop_fort, ///< arrêt de sûreté (limite_pression, depuis le zéro en l'air) ; la pointe a été relevée de 1 mm
        agite, ///< le bruit de la cellule dépasse le quart de la pression visée, même moyenné plus longtemps
        muet, ///< la cellule ne donne rien (figée, ou trop peu d'échantillons)
    };
    Sonde sonder(const Palpage &p, int32_t zero_f, bool toucher = false, float *contact_z = nullptr);
    bool patienter(uint32_t ms);

    /// Force qui compte comme un contact [g] : d'après le bruit mesuré au zéro en l'air (§5 bis)
    float seuil_contact() {
        return seuil_bruit(bruit_g, st_pression.load());
    }

    /// Arrêt de sûreté [g] pour la pression visée du stylo en cours (§5 bis)
    float limite() {
        return limite_pression(st_pression.load());
    }

    /// Zéro d'un palpage par le capteur : trop agité pour la pression visée, une fois de plus, plus long
    enum class Zero : uint8_t {
        ok,
        agite,
        muet, ///< relecture R4
    };
    Zero zero_calme() {
        if (!zero_en_l_air()) {
            return Zero::muet;
        }
        if (!trop_agite(bruit_g, st_pression.load())) {
            return Zero::ok;
        }
        if (!zero_en_l_air(zero_long_ms)) {
            return Zero::muet;
        }
        return trop_agite(bruit_g, st_pression.load()) ? Zero::agite : Zero::ok;
    }

    /// Arrêt net d'un mouvement (comme Marlin après une butée) : la file vidée, la position relue des moteurs. L'origine
    /// est gardée : à 10 mm/s au plus en Z, l'arrêt ne fait pas sauter de pas
    void arreter_net() {
        planner.quick_stop_and_resume();
        xyze_pos_t reel;
        planner.get_axis_position_mm(reel);
        reel[E_AXIS] = current_position[E_AXIS];
        planner.unapply_leveling(reel);
        current_position = reel;
        planner.set_position_mm(current_position);
    }

    enum class Fin : uint8_t {
        cible, ///< arrivé
        contact, ///< seuil de contact franchi (depuis zero_f), arrêt net
        trop_fort, ///< limite franchie (depuis le zéro en l'air), arrêt net ; à relever
        main, ///< « À la main » pendant le mouvement, arrêt net
        muet, ///< la cellule s'est tue en plein mouvement, arrêt net
        arret,
    };

    /// Un seul mouvement continu vers cible à v mm/s (bêta .49 : « la montée est saccadée »), surveillé du début à la fin
    /// (relecture de stylo-main) :
    /// - la cellule en haute précision, 30 ms pour que la voie se pose, puis (tare_du_pas) la tare du pas prise là ;
    /// - un seul bloc (do_segment = false : l'arrêt d'urgence de Prusa coupe sinon un mouvement Z en segments de 0,05 mm,
    ///   la file de 32 blocs se remplit et l'appel attend dans idle() avant toute lecture : seuls les derniers 1,55 mm
    ///   étaient surveillés), lancé tout de suite (start_moving) ; la boucle lit dès que le bloc est en file ;
    /// - chaque échantillon frais une fois d'après son horodatage ; plus de fraicheur_ms sans échantillon, ou la sûreté de
    ///   la cellule de Prusa déclenchée (armée ici : flux arrêté, échantillons indéfinis) : arrêt net (Fin::muet) ;
    /// - arrêt net à la limite (depuis le zéro en l'air) ou, si seuil > 0, au seuil de contact (depuis la tare du pas,
    ///   sinon le zéro en l'air). La pointe n'est pas relevée ici (l'appelant sait pourquoi il s'est arrêté) ;
    /// - STYLO-2 : porte fermée tête immobile, il attend la porte comme aller() et sonder() (parti porte fermée, step()
    ///   arrêtait le tracé)
    Fin mouvement_surveille(const xyz_pos_t &cible, float v, float seuil, float lim, bool tare_du_pas = false) {
        while (porte() == DoorSensor::State::door_closed) { // refermée pendant ce zéro : de nouveau
            // Pointe en l'air (seuil depuis le zéro en l'air) : le zéro a pu dériver pendant l'attente, il est repris
            if (!attendre_porte(Etape::porte_fermee) || (seuil > 0 && !tare_du_pas && !zero_en_l_air())) {
                return Fin::arret;
            }
        }
        Loadcell::HighPrecisionEnabler precision(loadcell);
        const uint32_t pose = ticks_ms() + pose_voie_ms;
        while (ticks_diff(pose, ticks_ms()) > 0) {
            if (arret()) {
                return Fin::arret;
            }
            idle(true);
        }
        int32_t zero_f = zero_air;
        if (tare_du_pas) {
            zero_f = brut(16);
        }
        Loadcell::ProbeSafetyArmer surete(loadcell);
        destination = current_position;
        destination.x = cible.x;
        destination.y = cible.y;
        destination.z = cible.z;
        const float z0 = current_position.z;
        prepare_internal_move_to_destination(v, { .do_segment = false });
        planner.start_moving();
        uint32_t t = loadcell.GetLastSampleTimeUs(), vu = ticks_ms(), ecart_max = 0;
        float premiere = NAN; // mm parcourus à la première lecture (port série)
        Fin fin = Fin::cible;
        while (planner.busy()) {
            if (arret()) {
                return Fin::arret;
            }
            if (loadcell.probe_safety_did_trip()) {
                fin = Fin::muet;
                break;
            }
            const uint32_t u = loadcell.GetLastSampleTimeUs();
            if (u == t) {
                if (ticks_diff(ticks_ms(), vu) > int32_t(fraicheur_ms)) {
                    fin = Fin::muet;
                    break;
                }
                idle(true);
                continue;
            }
            t = u;
            ecart_max = std::max<uint32_t>(ecart_max, uint32_t(ticks_diff(ticks_ms(), vu)));
            vu = ticks_ms();
            if (std::isnan(premiere)) {
                premiere = std::abs(planner.get_axis_position_mm(Z_AXIS) - z0);
            }
            const int32_t b = loadcell.get_raw_value();
            const bool trop = contact(force(b), lim);
            if (trop || (seuil > 0 && contact(en_g(b, zero_f), seuil))) {
                fin = trop ? Fin::trop_fort : Fin::contact;
                break;
            }
            if (voir_demande() == Demande::second) {
                st_demande = 0;
                fin = Fin::main;
                break;
            }
        }
        if (fin != Fin::cible) {
            arreter_net();
        }
        SERIAL_ECHOLNPAIR("pen move: end ", int(fin), ", first read after mm ", premiere, ", max gap ms ", ecart_max);
        if (fin == Fin::muet) {
            SERIAL_ECHOLNPGM("pen move: load cell silent, stop");
            arret_muet = !arret(); // tous les appelants arrêtent le tracé
        }
        return arret() ? Fin::arret : fin;
    }

    /// Montre l'étape e et attend un bouton de l'écran ; les pas demandés sont faits ici, dans les bornes b (et la force
    /// sur la pointe est montrée). Vers la pointe : le pas choisi en un mouvement surveillé, arrêt au contact puis à la
    /// limite
    Reponse attendre(Etape e, Bornes *b = nullptr) {
        st_demande = 0;
        st_bouts = b ? b->bouts() : 0;
        st_etape = e;
        for (;;) {
            idle(true);
            if (arret()) {
                return Reponse::arret;
            }
            if (b) {
                force(loadcell.get_raw_value());
                st_bouts = b->bouts();
            }
            const DemandeLue d = prendre_demande();
            const Demande k = Demande(d.demande);
            if (k == Demande::valider) {
                return Reponse::valider;
            }
            if (k == Demande::second) {
                return Reponse::second;
            }
            if (!b || k < Demande::pas_x || k > Demande::pas_z) {
                continue;
            }
            if (porte() == DoorSensor::State::door_closed) { // STYLO-2 : le pas est abandonné, la main est à la porte
                if (!attendre_porte(Etape::porte_fermee)) {
                    return Reponse::arret;
                }
                continue;
            }
            const auto axe = AxisEnum(uint8_t(k) - uint8_t(Demande::pas_x));
            xyz_pos_t cible = current_position.xyz();
            cible[axe] += d.centiemes / 100.f;
            if (b->refus_bas && axe == Z_AXIS && cible.z < b->min.z && current_position.z <= b->min.z + 0.001f) {
                return Reponse::trop_bas;
            }
            if ((axe != Z_AXIS || cible.z < current_position.z) && !cellule_repond()) { // rien ne surveillerait ce pas
                arret_muet = !arret();
                return Reponse::arret;
            }
            if (axe == Z_AXIS && cible.z < current_position.z) {
                // §5 : au-dessus de la limite (depuis le zéro en l'air), le plateau ne monte plus
                if (contact(force(brut(2)), limite())) {
                    continue;
                }
                // Le pas choisi, en un seul mouvement (bêta .49 : « faire confiance à l'utilisateur ») ; bornes de la
                // machine seules (Z minimal, R7). Avant le contact : arrêt au seuil (depuis la tare de ce pas) ; après
                // lui, la limite seule (depuis le zéro en l'air). T184 : à la même vitesse du début à la fin du geste
                // (avant : 1 mm/s après le contact) ; R3 : la moitié de vitesse_sure (vitesse_main), pic à l'arrêt borné
                cible.z = std::max(b->min.z, cible.z);
                st_bouge = true; // l'écran grise les touches le temps du pas
                const Fin fin = mouvement_surveille(cible, vitesse_main(limite(), seuil_contact()), b->contact ? 0 : seuil_contact(), limite(), !b->contact);
                st_bouge = false;
                st_demande = 0; // relecture R6 : un appui pressé pendant ce pas ne se fait pas après lui
                switch (fin) {
                case Fin::contact:
                    b->contact = true;
                    break;
                case Fin::trop_fort: {
                    relever(remontee);
                    const Etape avant = st_etape;
                    const int16_t v0 = st_valeurs[0]; // R5 : le texte de l'étape d'avant en dépend (placer_rond : « trouvé loin »)
                    st_valeurs[0] = int16_t(std::lround(limite()));
                    st_valeurs[1] = 0; // la suite : la même étape
                    if (attendre(Etape::trop_fort) == Reponse::arret) {
                        return Reponse::arret;
                    }
                    st_valeurs[0] = v0;
                    st_etape = avant;
                    break;
                }
                case Fin::arret:
                case Fin::muet: // la cellule s'est tue : plus rien n'est surveillé, le tracé s'arrête (Garde de M2021)
                    return Reponse::arret;
                default:
                    break; // le pas est fait
                }
                continue;
            }
            if (axe != Z_AXIS && contact(force(brut(2)), limite())) { // relecture D-F : pointe qui appuie, pas de X/Y
                relever(remontee);
                continue;
            }
            cible[axe] = std::clamp(cible[axe], b->min[axe], b->max[axe]);
            if (axe == Z_AXIS) {
                aller(cible.x, cible.y, cible.z); // le plateau descend : la pointe s'éloigne
                b->contact = false; // STYLO-4 : en remontant, il s'arrête de nouveau au contact (depuis la tare du pas), pas à la limite
                continue;
            }
            st_bouge = true;
            const Fin fin = mouvement_surveille(cible, vitesse_xy_main, 0, limite()); // X/Y : la limite seule
            st_bouge = false;
            st_demande = 0;
            if (fin == Fin::arret || fin == Fin::muet) {
                return Reponse::arret;
            }
            if (fin == Fin::trop_fort) {
                relever(remontee);
            }
        }
    }

    /// « Trop de pression » (st_valeurs[0] : la limite) ; a_la_main : le calage à la main suit, le texte le dit (audit du
    /// 22/12, n° 120)
    Reponse dire_trop_fort(bool a_la_main) {
        st_valeurs[1] = a_la_main;
        return attendre(Etape::trop_fort);
    }

    /// Vers l'échange de stylo : l'écran dit que la tête bouge, au lieu de garder l'étape finie et ses boutons (audit du
    /// 22/12, n° 47)
    void aller_echange() {
        if (current_position.x != echange.x || current_position.y != echange.y || current_position.z != z_echange) {
            montrer(Etape::trajet);
            aller(echange.x, echange.y, z_echange);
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
        return (m[0] || m[1]) && plausible(p, plausible_aide_mm) ? p : buse_au_rond_nominale; // R5 : un centre confirmé aussi
    }

    /// Le maillage de Marlin, nivellement coupé : la correction lue sous la buse est celle du plateau sous la pointe
    void decaler() {
        float *copie = static_cast<float *>(malloc_fallible(sizeof(ubl.z_values)));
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
    /// M203 et M201 X Y d'office, Z plafonné, accélération du mode, plateau à Z 120, puis « Posez la base » (E5)
    void preparer() {
        if (!maillage_stylo) {
            set_bed_leveling_enabled(false);
            decaler();
        }
        if (!sauve.pose) {
            const user_planner_settings_t &u = planner.user_settings;
            sauve = { true, soft_endstop, soft_endstops_enabled, position_shift, {}, { u.max_acceleration_mm_per_s2[X_AXIS], u.max_acceleration_mm_per_s2[Y_AXIS] }, u.acceleration, u.travel_acceleration, planner.z_fade_height, planner.leveling_active, crash_s.is_active() };
            sauve.vitesses_max.set(u.max_feedrate_mm_s[X_AXIS], u.max_feedrate_mm_s[Y_AXIS], u.max_feedrate_mm_s[Z_AXIS]);
        }
        // T187d (relecture C2) : M203 X Y et M201 X Y aux valeurs d'office de Prusa, pas à celles que le dernier G-code 3D a
        // laissées (PrusaSlicer les écrit en tête) : les essais de PrintForge mesurent la machine. Ces valeurs (350 mm/s et
        // 10 000 mm/s²) sont le niveau de Prusa ; apply_settings l'impose pendant un fichier stylo (T228), et
        // 160 et 2 500 en mode silencieux
        constexpr feedRate_t vitesses_prusa[] = DEFAULT_MAX_FEEDRATE;
        constexpr uint32_t accels_prusa[] = DEFAULT_MAX_ACCELERATION;
        user_planner_settings_t s = planner.user_settings;
        s.max_feedrate_mm_s[X_AXIS] = vitesses_prusa[X_AXIS];
        s.max_feedrate_mm_s[Y_AXIS] = vitesses_prusa[Y_AXIS];
        s.max_acceleration_mm_per_s2[X_AXIS] = accels_prusa[X_AXIS];
        s.max_acceleration_mm_per_s2[Y_AXIS] = accels_prusa[Y_AXIS];
        s.max_feedrate_mm_s[Z_AXIS] = std::min(sauve.vitesses_max.z, vitesse_z);
        s.acceleration = s.travel_acceleration = acceleration;
        planner.apply_settings(s);
        // STY-06 : la détection de choc de Prusa reste comme elle est ; un choc arrête le tracé (arret_sur_choc), jamais
        // de nouvelle origine avec un stylo monté
        set_z_fade_height(0, false);
        set_bed_leveling_enabled(true);
        montrer(Etape::trajet);
        do_blocking_move_to_z(z_echange, vitesse_z);
        attendre(Etape::base); // la suite est M2021, qui montre l'étape suivante
    }

    /// M204 P T. Les mouvements du stylo n'ont pas d'E : le planificateur prend T (_populate_block), borné par M201 X Y
    /// (10 000 mm/s², 2 500 en mode silencieux). Pas en ligne : sa copie des réglages (une centaine d'octets) ne reste pas
    /// dans la pile de m2021 pendant les calages
    [[gnu::noinline]] void poser_accel(float p, float t) {
        user_planner_settings_t s = planner.user_settings;
        s.acceleration = p;
        s.travel_acceleration = t;
        planner.apply_settings(s);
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

    /// Palpage pas à pas (stylo_math::palper_pas, testé contre un ressort) : un pas, mouvement fini, puis deux
    /// échantillons frais. f part de zero_f (le zéro en l'air, ou la tare d'un pas à la main) ; la limite de 250 g part
    /// toujours du zéro en l'air. Arrêt de sûreté : pointe relevée de 1 mm ; course au bout ou pression pas atteinte :
    /// relevée de 2 mm (pas pour un toucher du rond ni un pas à la main, toucher : la suite remonte d'elle-même)
    Sonde sonder(const Palpage &p, int32_t zero_f, bool toucher, float *contact_z) {
        Loadcell::HighPrecisionEnabler precision(loadcell); // comme les palpages de Prusa : toute la cadence à la cellule
        float z_contact = NAN;
        bool fin = false; // le dernier pas était fin : attente, puis une moyenne (§5 bis)
        for (;;) {
            if (arret()) {
                return Sonde::arret; // l'arrêt de Prusa lève le plateau (retract_and_lift)
            }
            if (voir_demande() == Demande::second) {
                st_demande = 0;
                relever(releve_sortie);
                return Sonde::main;
            }
            if (!porte_ouverte()) {
                return Sonde::arret;
            }
            if (fin && !patienter(fine_attente_ms)) {
                return Sonde::arret;
            }
            const int32_t b = brut(fin ? fine_echantillons : 2);
            const PasSuivant s = palper_pas(p, current_position.z, en_g(b, zero_f), force(b), z_contact);
            switch (s.suite) {
            case Suite::descendre:
                fin = current_position.z - s.z <= fine_pas + 0.001f;
                do_blocking_move_to_z(s.z, fin ? fine_vitesse : approche_vitesse);
                break;
            case Suite::atteint:
                if (contact_z) {
                    *contact_z = std::isnan(z_contact) ? current_position.z : z_contact;
                }
                return Sonde::contact;
            case Suite::trop_fort:
                relever(remontee);
                st_valeurs[0] = int16_t(std::lround(p.limite));
                return Sonde::trop_fort;
            case Suite::course:
                if (!toucher) {
                    relever(releve_sortie);
                }
                return Sonde::vide;
            case Suite::pas_atteint:
                relever(releve_sortie);
                return Sonde::pression;
            }
        }
    }

    /// Calage Z par le capteur (§5) : un palpage depuis la pointe en l'air, pas fins autour du dépassement connu, jusqu'à
    /// la pression visée ; jamais plus de 3 mm sous le contact attendu, quoi que dise la cellule (feuille, T176 : jamais
    /// plus de feuille_course sous lui). z : Z natif de la buse à la pression visée, puis la pointe est relevée de 2 mm
    Sonde palper(float d_connu, float &z, bool feuille = false) {
        if (const Zero c = zero_calme(); c != Zero::ok) {
            return c == Zero::muet ? Sonde::muet : Sonde::agite;
        }
        const Palpage p = feuille ? palpage_feuille(d_connu, seuil_contact(), st_pression.load())
            : depassement_valide(d_connu) ? palpage_z(d_connu, seuil_contact(), st_pression.load())
                                          : palpage_premier(seuil_contact(), st_pression.load()); // T178 : premier calage
        if (current_position.z > p.z_fin) { // l'approche en un mouvement, arrêt net au contact (bêta .49)
            const xyz_pos_t cible { current_position.x, current_position.y, p.z_fin };
            switch (mouvement_surveille(cible, std::min(vitesse_sure(p.limite, p.seuil), p.vitesse_max), p.seuil, p.limite)) { // C1 : 3 mm/s au premier calage
            case Fin::trop_fort:
                relever(remontee);
                st_valeurs[0] = int16_t(std::lround(p.limite));
                return Sonde::trop_fort;
            case Fin::main:
                relever(releve_sortie);
                return Sonde::main;
            case Fin::arret:
            case Fin::muet:
                return Sonde::arret;
            case Fin::cible:
            case Fin::contact: // un stylo plus long que la mémoire : la passe fine part d'ici
                break;
            }
        }
        float zc = NAN;
        const Sonde s = sonder(p, zero_air, false, &zc);
        if (s == Sonde::contact) {
            z = current_position.z;
            souplesse = std::max(0.f, zc - z); // la course du seuil à la pression : la souplesse de cette pointe
            relever(releve_sortie);
        }
        return s;
    }

    enum class Auto : uint8_t {
        ok,
        main, ///< calage à la main (demandé, ou le capteur ne sent pas le stylo)
        arret,
        premier, ///< T185 : stylo pas senti où on l'attendait : la recherche complète du premier calage, test du doigt compris
    };

    /// Cellule écartée au zéro (R4) ou trop agitée : la raison en clair (et déjà sur le port série), puis à la main
    Auto cellule_ecartee(bool agitee) {
        if (agitee) {
            st_valeurs[0] = int16_t(std::lround(bruit_g));
            st_valeurs[1] = int16_t(st_pression.load());
            SERIAL_ECHOLNPAIR("pen sensor refused: too noisy, sigma g ", bruit_g, " for g ", int(st_pression.load()));
            return attendre(Etape::trop_agite) == Reponse::valider ? Auto::main : Auto::arret;
        }
        st_valeurs[0] = int16_t(vie);
        st_valeurs[1] = int16_t(std::min<uint32_t>(vie_n, 9999));
        st_valeurs[2] = int16_t(vie_ms);
        return attendre(Etape::cellule_ecartee) == Reponse::valider ? Auto::main : Auto::arret;
    }

    /// Test du doigt (STY-01, C1) : une poussée nette sur la pointe (au moins max(2 × seuil, P/2)), puis le relâchement
    /// avant tout mouvement ; sinon, à la main. T181 : le zéro était pris pendant que l'écran montrait encore l'étape d'avant
    /// (« Serrez la vis », « Stylo détecté »), main peut-être sur le stylo : l'étape du test s'affiche d'abord, « Ne
    /// touchez pas le stylo. » (st_valeurs[0] = 0) pendant 1 s puis pendant le zéro ; ensuite la force à atteindre
    /// (st_valeurs[0]), la force en direct, et « Lâchez la pointe. » dès la poussée vue (st_valeurs[1]). C1 (relecture du
    /// lot 52) : la force montrée part du repos du test (celui d'où la poussée et le relâchement se comptent) ; une poussée
    /// jamais relâchée fait tout reprendre au bout de 3 s, depuis « Ne touchez pas le stylo » (zéro neuf)
    Auto tester_doigt() {
        for (;;) {
            st_demande = 0;
            st_valeurs[0] = 0;
            st_valeurs[1] = 0;
            st_etape = Etape::doigt;
            if (!patienter(doigt_attente_ms)) {
                return Auto::arret;
            }
            if (!zero_en_l_air()) { // relecture R3, R4 : le zéro et son bruit d'abord, puis le seuil
                return cellule_ecartee(false);
            }
            const float seuil = seuil_contact();
            st_valeurs[0] = int16_t(std::lround(doigt_poussee(seuil, st_pression.load())));
            // R2 (relecture du lot 52) : la boucle lit la cellule en haute précision, comme le zéro et le bruit d'où le seuil et
            // la bande « calme » viennent (D-C) ; hors d'elle, la voie partagée avec le capteur de filament peut être plus
            // bruitée, et le calme ne viendrait jamais. Après le zéro (qui a la sienne : pas d'imbrication) ; la voie se pose
            Loadcell::HighPrecisionEnabler precision(loadcell);
            if (!patienter(pose_voie_ms)) {
                return Auto::arret;
            }
            TestDoigt test;
            for (Doigt r = Doigt::attendre; r != Doigt::reprendre;) {
                idle(true);
                if (arret()) {
                    return Auto::arret;
                }
                if (Demande(prendre_demande().demande) == Demande::second) {
                    return Auto::main;
                }
                const float f = en_g(brut(2), zero_air);
                r = test.lire(f, seuil, st_pression.load(), ticks_ms());
                st_force = int16_t(std::clamp(f - test.repos, -9999.f, 9999.f)); // C1 : depuis le repos
                st_valeurs[1] = test.pousse;
                if (r == Doigt::reussi) {
                    return Auto::ok;
                }
            }
            SERIAL_ECHOLNPGM("pen finger test: push never released in 3 s, test restarted");
        }
    }

    /// Le capteur ne sent pas le stylo (T185 : « Rien senti jusqu'à Z 7. », la borne en clair) ou, rond, le rond reste
    /// introuvable (T182c), ou loin, il a été trouvé trop loin de sa place prévue (R5) : le dire, puis calage à la main
    Auto vers_la_main(bool rond, bool loin = false) {
        st_valeurs[0] = rond ? 0 : int16_t(std::lround(e8_buse_z_min));
        st_valeurs[1] = rond && loin;
        return attendre(Etape::refus_capteur) == Reponse::valider ? Auto::main : Auto::arret;
    }

    /// Dépassement du dernier calage réussi (§5) : il borne la course à 3 mm sous le contact attendu ; sans lui (0 : aucun,
    /// ou pas plausible), premier calage par le capteur depuis Z 91 (T178)
    float depassement_connu() {
        return od3d_store().od3d_stylo_depasse.get() / 100.f;
    }

    /// §5, point 4 : un calage par le capteur sans contact, ou arrêté par une limite, oublie le test du doigt (et, la
    /// course au bout, le dépassement : le stylo a changé)
    void oublier(bool depasse) {
        od3d_store().od3d_stylo_doigt.set(false);
        if (depasse) {
            od3d_store().od3d_stylo_depasse.set(0);
        }
    }

    /// §9.3 : dépassement par le capteur, pointe au-dessus de la poche (calage X/Y approché : la poche est large) ; q : la
    /// buse au-dessus du point de la poche de ce calage (T183)
    Auto z_auto(Point q, float z0, float &d) {
        const float dc = depassement_connu();
        const bool premier = !depassement_valide(dc); // T178 : aucun calage réussi en mémoire, la descente part de Z 91
        // L'étape avant le trajet : il se faisait sous l'étape finie, et une demande pressée pendant lui était perdue (audit du
        // 22/12, n° 47)
        st_demande = 0;
        st_valeurs[0] = premier; // T178 : « Premier calage : c'est plus long. »
        st_etape = Etape::auto_z;
        aller(q.x, q.y, z0);
        do_blocking_move_to_z(z_libre(dc), vitesse_z); // vite jusque-là : aucun stylo plausible n'y touche
        if (voir_demande() == Demande::second) {
            st_demande = 0;
            return Auto::main;
        }
        switch (palper(dc, d)) {
        case Sonde::contact:
            return Auto::ok;
        case Sonde::vide:
            oublier(true); // le test du doigt et le dépassement : la suite est un premier calage
            if (premier) { // T178 : rien senti jusqu'à Z 7 : pas d'« endroit attendu », le capteur ne sent pas le stylo
                return vers_la_main(false);
            }
            // T185 (bêta .51 : « il a échoué une fois car il n'est pas monté assez haut ») : rien senti à la course sans la
            // cellule (3 mm sous le contact attendu, ou Z 7 pour un stylo très court) : le stylo est sans doute remonté dans
            // la bague depuis le calage précédent. Plus « à la main » : la borne dite en clair, puis la recherche complète
            // du premier calage (T178), test du doigt compris (C1 : sans dépassement connu, seule la cellule borne)
            st_valeurs[0] = course_montree(dc); // R6 : 0, « moins d'1 mm »
            return attendre(Etape::refus_course) == Reponse::valider ? Auto::premier : Auto::arret;
        case Sonde::trop_fort:
            oublier(false);
            return dire_trop_fort(true) == Reponse::valider ? Auto::main : Auto::arret;
        case Sonde::pression:
            return attendre(Etape::refus_pression) == Reponse::valider ? Auto::main : Auto::arret;
        case Sonde::agite:
            return cellule_ecartee(true);
        case Sonde::muet:
            oublier(false);
            return cellule_ecartee(false);
        case Sonde::main:
            return Auto::main;
        case Sonde::arret:
            break;
        }
        return Auto::arret;
    }

    /// §9.4 : centre du rond par ses bords (stylo_math::chercher_rond), dépassement d connu. La pointe ne descend jamais
    /// sous « dessus − 1,5 mm » : ni le cadre ni la poche ne sont à sa portée. T182c : rond introuvable autour de depart
    /// (nouvelle pièce, base déplacée) : l'utilisateur amène la pointe au-dessus du rond avec la croix, puis la même
    /// recherche repart de là, une fois ; le centre trouvé devient le dernier centre (od3d_stylo_xy) : une future pièce est
    /// prise en compte sans nouveau firmware, dans la marge de R6 (plausible, 12 mm)
    Auto xy_auto(Point depart, float d) {
        float haut = 0, bas = 0;
        bool dessus = false, main = false;
        const float dessus_max = d + rond_haut + rond_haut_tolerance; // la buse, pointe sur le plus haut dessus possible du rond
        const auto touche = [&](Point p) {
            for (uint8_t refait = 0;; ++refait) {
                aller(p.x, p.y, haut);
                // R4 : la tête se pose avant la tare de ce toucher
                if (!patienter(toucher_pose_ms)) {
                    main = false;
                    return Toucher::erreur;
                }
                // Un seul mouvement jusqu'à « bas », arrêt net au contact (bêta .49 : plus de pas fins arrêt-départ). T182b : le
                // contact se compte depuis une tare prise pointe en l'air au début de ce toucher (tare_du_pas), plus depuis le
                // zéro du début de la recherche. Une recherche fait jusqu'à 45 touchers en une minute, chacun pousse la pointe
                // jusqu'à la limite au pire : un reste de force (stylo ou pièce imprimée, comme au test du doigt, T181) ou la
                // dérive de la cellule au-delà du seuil (5 g) faisait voir un contact dès le départ de chaque toucher, en l'air :
                // la recherche d'un bord avançait de 1 mm en 1 mm sur une ligne sans descendre, jusqu'au refus (« il fait une
                // ligne et ne touche même pas le rond »). La limite reste comptée depuis le zéro en l'air (§5)
                const Fin f = mouvement_surveille({ p.x, p.y, bas }, vitesse_sure(limite(), seuil_contact()), seuil_contact(), limite(), true);
                if (f == Fin::trop_fort) {
                    relever(remontee);
                    oublier(false);
                    st_valeurs[0] = int16_t(std::lround(limite()));
                    (void)dire_trop_fort(true); // puis à la main (ou arrêt)
                    main = true;
                    return Toucher::erreur;
                }
                if (f == Fin::main || f == Fin::arret || f == Fin::muet) {
                    if (f == Fin::main) {
                        relever(releve_sortie);
                    }
                    main = f == Fin::main;
                    return Toucher::erreur;
                }
                if (f == Fin::cible) {
                    return Toucher::vide;
                }
                const float z = current_position.z;
                if (contact_impossible(z, dessus, dessus_max, haut)) { // R4 : un contact en l'air, pas le rond
                    SERIAL_ECHOLNPAIR("pen disc touch: impossible contact at ", z, ", redo ", int(refait));
                    if (refait < toucher_refaits_max) {
                        continue; // aller() remonte d'abord à « haut »
                    }
                    main = vers_la_main(true) == Auto::main; // trois de suite : la recherche s'arrête, l'écran le dit, calage à la main
                    return Toucher::erreur;
                }
                if (!dessus) { // premier contact : le dessus du rond fixe la suite
                    dessus = true;
                    haut = z + au_dessus_du_rond;
                    bas = z - profondeur_toucher(souplesse, seuil_contact(), st_pression.load()); // juste sous le dessus : le cône d'un feutre ne touche pas le bord
                }
                do_blocking_move_to_z(haut, vitesse_z);
                return Toucher::contact;
            }
        };
        const auto garder = [&](Point centre) {
            buse_rond = centre;
            xy_cale = true;
            od3d_store().od3d_stylo_xy.set(std::array<int16_t, 2> { int16_t(std::lround(centre.x * 100)), int16_t(std::lround(centre.y * 100)) });
        };
        bool loin = false; // R5 : le rond a été trouvé, mais trop loin de sa place prévue : le dire tel quel
        for (bool aide = false;; aide = true) {
            const float marge = aide ? plausible_aide_mm : plausible_mm; // R5 : jusqu'à 25 mm, le rond montré par l'utilisateur
            loin = false;
            st_demande = 0;
            st_etape = Etape::auto_xy;
            haut = d + rond_haut + rond_haut_tolerance + au_dessus_du_rond; // pointe au-dessus du rond, entre deux touchers
            bas = d + rond_haut - rond_haut_tolerance;
            dessus = false;
            aller(depart.x, depart.y, haut);
            if (const Zero c = zero_calme(); c != Zero::ok) { // pointe au-dessus du rond : le zéro de la limite (§5)
                if (c == Zero::muet) {
                    oublier(false);
                }
                return cellule_ecartee(c == Zero::agite);
            }
            { // §4 du plan du 11/12 : d'abord les seuls bords, depuis le dernier centre ; le rond pas là, la recherche complète
                Rond r {};
                const Recherche res = chercher_rond_rapide(depart, touche, r);
                if (res == Recherche::erreur) {
                    return main ? Auto::main : Auto::arret;
                }
                aller(current_position.x, current_position.y, haut);
                if (res == Recherche::ok && plausible(r.centre, marge)) {
                    garder(r.centre);
                    return Auto::ok;
                }
                loin = loin || res == Recherche::ok;
            }
            for (uint8_t essai = 0; essai < 2; ++essai) {
                Rond r {};
                const Recherche res = chercher_rond(depart, touche, r);
                if (res == Recherche::erreur) {
                    return main ? Auto::main : Auto::arret;
                }
                aller(current_position.x, current_position.y, haut);
                if (res == Recherche::ok && plausible(r.centre, marge)) {
                    garder(r.centre);
                    return Auto::ok;
                }
                loin = loin || res == Recherche::ok;
                if (res != Recherche::diametre || essai > 0) {
                    break;
                }
                if (attendre(Etape::refus_refaire) != Reponse::valider) { // « Calage à refaire », une fois
                    return Auto::arret;
                }
                st_etape = Etape::auto_xy;
            }
            if (aide) {
                break;
            }
            // T182c : la pointe part de la hauteur du calage à la main (2 mm au-dessus du plus haut dessus possible du rond)
            // et ne descend jamais sous ce dessus ; X/Y à 25 mm au plus du nominal (R5), comme le calage à la main.
            // valeurs[0] : le rond a été trouvé, loin de sa place prévue (R5 : pas « introuvable »)
            aller(current_position.x, current_position.y, std::max(current_position.z, dessus_max + e7_au_dessus_du_rond));
            const Point n = buse_au_rond_nominale;
            Bornes b = bornes({ n.x - plausible_aide_mm, n.y - plausible_aide_mm }, { n.x + plausible_aide_mm, n.y + plausible_aide_mm }, dessus_max, false);
            st_valeurs[0] = loin;
            if (attendre(Etape::placer_rond, &b) != Reponse::valider) {
                return Auto::arret;
            }
            depart = { current_position.x, current_position.y };
            SERIAL_ECHOLNPAIR("pen disc search restarts from the user's point ", depart.x, " ", depart.y);
        }
        return vers_la_main(true, loin);
    }

    /// Le temps d'un code M : porte fermée, nos trajets attendent qu'elle s'ouvre (pas de pause de Prusa)
    struct CodeM {
        CodeM() { en_code_m = true; }
        ~CodeM() { en_code_m = false; }
    };

    /// Relecture R1 : M2020 ou M2021 qui finit sans avoir fait son travail arrête l'impression ; le fichier ne repart
    /// jamais sans les décalages et la butée du stylo en cours
    struct Garde {
        bool fait = false;
        ~Garde() {
            if (!fait && !marlin_server::aborting_or_aborted()) {
                marlin_server::print_abort();
                arret_voulu = true; // STYLO-3 : sans effet pendant une mise en pause : step() le refait
            }
        }
    };

    /// T179 : impression 3D, porte-stylo monté, vis du stylo encore là (elle toucherait la vitre quand la tête est devant ;
    /// le porte-stylo seul ne touche ni à droite ni la porte) : « Retirez la vis du stylo. » avec « C'est fait », avant
    /// l'origine (début de G28_no_parser : rien n'a encore bougé). R2 : la buse et le plateau chauffent pendant l'attente,
    /// elle dure 10 min au plus (attente_vis_ms), puis l'impression s'arrête et « Vis du stylo pas retirée : impression
    /// arrêtée. ». Fil de Marlin, dans un G-code (idle() y traite l'arrêt). false : arrêt
    bool retirer_vis() {
        SERIAL_ECHOLNPGM("pen screw mounted: homing waits for its removal");
        const Etape avant = st_etape;
        const uint32_t debut = ticks_ms();
        st_demande = 0;
        st_etape = Etape::retirer_vis;
        for (;;) {
            idle(true);
            if (arret()) {
                break;
            }
            if (Demande(prendre_demande().demande) == Demande::valider) {
                set_vis(false);
                st_etape = avant;
                return true;
            }
            if (uint32_t(ticks_diff(ticks_ms(), debut)) >= attente_vis_ms) {
                SERIAL_ECHOLNPGM("pen screw not removed in 10 min: print stopped");
                arret_vis = true;
                marlin_server::print_abort();
                break;
            }
        }
        st_etape = avant;
        return false;
    }

    /// Avant la première origine : porte ouverte (le porte-stylo dépasse devant) ; fermée, on l'attend, avec le décompte
    /// (T175 : la suite peut bouger aussitôt, plateau ou origine X/Y du raccourci) ; capteur absent, l'utilisateur le
    /// confirme ; false : arrêt
    bool ouvrir_porte() {
        st_demande = 0;
        st_etape = Etape::porte_ouvrir;
        for (;;) {
            const DoorSensor::State s = porte();
            if (s == DoorSensor::State::door_open) {
                return true;
            }
            if (s == DoorSensor::State::door_closed) {
                return attendre_porte(Etape::porte_ouvrir);
            }
            idle(true);
            if (arret()) {
                return false;
            }
            if (Demande(prendre_demande().demande) == Demande::valider && porte() == DoorSensor::State::sensor_detached) {
                return true; // capteur absent : « Elle est ouverte »
            }
        }
    }

    /// ms d'attente (tête immobile) ; false : arrêt
    bool patienter(uint32_t ms) {
        const uint32_t fin = ticks_ms() + ms;
        while (ticks_diff(fin, ticks_ms()) > 0) {
            idle(true);
            if (arret()) {
                return false;
            }
        }
        return true;
    }

    /// Échantillons bruts de la cellule pendant ms, tête immobile
    Serie peser(uint32_t ms) {
        Serie serie;
        if (!cellule_repond()) {
            return serie; // morte : WaitBarrier() ne rendrait jamais la main ; le zéro qui suit l'écarte et le dit
        }
        const uint32_t fin = ticks_ms() + ms;
        while (ticks_diff(fin, ticks_ms()) > 0 && !arret()) {
            loadcell.WaitBarrier();
            serie.ajouter(loadcell.get_raw_value());
        }
        return serie;
    }

    enum class Calage : uint8_t {
        arret,
        ok,
        e6, ///< refus : retour à « Stylo i sur n »
        premier, ///< T185 : le test du doigt puis le premier calage, sans repasser par « Stylo i sur n »
    };

    /// R7, R9 pour un dépassement d mesuré (à la main ou par le capteur) ; R8 avec le décalage pointe − buse lu au calage
    /// X/Y (requis : degagement_requis(), 0 : pas encore)
    Calage controler(float d, Reponse r = Reponse::valider, float requis = 0) {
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
        if (refus == Etape::aucune) {
            return Calage::ok;
        }
        return attendre(refus) == Reponse::valider ? Calage::e6 : Calage::arret;
    }

    /// T176 : la hauteur sur la feuille, au point de M2021 (le premier point du premier trait : le petit point du toucher
    /// sera recouvert par le trait), après le calage X/Y (la buse y va avec le décalage mesuré) et un calage Z réussi par
    /// le capteur dans la poche (il donne l'attendu). Comme dans la poche : zéro en l'air, mouvement surveillé jusqu'à
    /// feuille_dessus au-dessus de l'attendu, pas fins jusqu'à la pression visée, limite de force, jamais plus de
    /// feuille_course sous l'attendu ; puis la pointe remonte. d : le dépassement de la poche, remplacé par celui de la
    /// feuille (papier déduit) s'il est à moins de feuille_ecart_max de l'attendu. A6 : feuille plus haute que cela, rien
    /// senti, ou trop de pression : le calage s'arrête, le dit, et revient à « Stylo i sur n » (jamais la poche en silence :
    /// la pointe appuierait d'autant plus). STYLO-2 : « Arrêter » pendant le toucher revient aussi à « Stylo i sur n » (le
    /// tracé ne part pas pendant la question). Pression pas atteinte, cellule agitée ou muette au zéro : la poche reste (port
    /// série), comme pour un fichier sans X Y
    /// STYLO-2, STYLO-5 : « Arrêter » sur une étape sans bouton à elle (le toucher de la feuille, « Stylo détecté ») : l'écran
    /// pose « Êtes-vous sûr ? » ; rien ne bouge avant la réponse. « Oui » : l'arrêt de Prusa (false) ; tout autre fin de la
    /// question (« Non », boîte fermée) : l'écran envoie valider pour l'étape montrée (true). Pendant l'attente, step()
    /// tourne (idle) ; feuille : la force reste montrée et, au-delà de la limite, la pointe remonte (comme attendre()). La
    /// porte : rien ne bouge ici, et le mouvement d'après l'attend (aller). Sans réponse en 2 min (écran qui ne répond plus) :
    /// true, la suite d'avant
    bool attendre_reponse(bool feuille) {
        constexpr uint32_t reponse_max_ms = 120'000;
        const uint32_t debut = ticks_ms();
        while (uint32_t(ticks_diff(ticks_ms(), debut)) < reponse_max_ms) {
            idle(true);
            if (arret()) {
                return false;
            }
            if (Demande(prendre_demande().demande) == Demande::valider) {
                return true;
            }
            if (feuille && contact(force(loadcell.get_raw_value()), limite())) {
                relever(remontee);
            }
        }
        SERIAL_ECHOLNPGM("pen mode: no answer to the stop question");
        return true;
    }

    Calage caler_sur_feuille(float &d) {
        const Point b = buse_sur_feuille(buse_rond, point_z);
        // aller() monte d'abord si la pointe est plus bas (calage X/Y à la main : 12,5 mm au moins) : le X/Y se fait toujours
        // à 14 mm au moins au-dessus de la tôle (le plus haut rond possible : 12,5 mm ; la base : 5 mm ailleurs)
        st_demande = 0;
        st_etape = Etape::auto_feuille;
        aller(b.x, b.y, d + papier + survol);
        if (arret()) {
            return Calage::arret;
        }
        if (voir_demande() == Demande::second) { // « Arrêter » pendant le trajet (audit du 22/12, n° 47)
            st_demande = 0;
            return attendre_reponse(true) ? Calage::e6 : Calage::arret;
        }
        float z = NAN;
        const Sonde s = palper(d + papier, z, true);
        switch (s) {
        case Sonde::arret:
            return Calage::arret;
        case Sonde::contact: {
            if (voir_demande() == Demande::second) { // STY-6 : « Arrêter » touché pendant la descente, vu seulement après
                st_demande = 0;
                return attendre_reponse(true) ? Calage::e6 : Calage::arret;
            }
            const float df = depassement_feuille(d, z);
            SERIAL_ECHOLNPAIR("pen paper touch: depth ", df, ", pocket ", d, ", contact ", z);
            if (std::isnan(df)) { // A6 : la feuille est plus haute que prévu (carton, pile, pas à plat)
                st_valeurs[0] = feuille_plus_haute_mm(d, z);
                return attendre(Etape::refus_feuille) == Reponse::valider ? Calage::e6 : Calage::arret;
            }
            d = df;
            return Calage::ok;
        }
        case Sonde::trop_fort: // A6 : la feuille n'est pas où on l'attendait ; dit (palper : la limite), puis retour à E6
            oublier(false);
            return dire_trop_fort(false) == Reponse::valider ? Calage::e6 : Calage::arret;
        case Sonde::vide: // A6 : rien senti 1 mm sous l'attendu : le stylo est remonté dans la bague, ou la feuille manque
            SERIAL_ECHOLNPAIR("pen paper touch: nothing felt, pocket ", d);
            st_valeurs[0] = 0;
            st_valeurs[1] = int16_t(std::lround(feuille_course)); // T185 : la borne en clair
            return attendre(Etape::refus_feuille) == Reponse::valider ? Calage::e6 : Calage::arret;
        case Sonde::main: // STYLO-2 : « Arrêter » (pas de « À la main » ici) : la descente arrêtée, rien ne bouge avant la réponse ;
            // « Non » : « Stylo i sur n », jamais la poche en silence
            return attendre_reponse(true) ? Calage::e6 : Calage::arret;
        case Sonde::pression:
        case Sonde::agite:
        case Sonde::muet:
            break;
        }
        SERIAL_ECHOLNPAIR("pen paper touch failed: ", int(s), ", pocket kept ", d);
        if (voir_demande() == Demande::second) { // STY-6 : « Arrêter » touché pendant la descente, vu seulement après
            st_demande = 0;
            return attendre_reponse(true) ? Calage::e6 : Calage::arret;
        }
        return Calage::ok;
    }

    /// Le dépassement d'abord, la pointe dans la poche (calage X/Y approché : la poche est large), selon le mode : par
    /// gravité (bague vide, le stylo glisse jusqu'à la tôle), par le capteur, ou à la main (E8). Puis le X/Y, dépassement
    /// connu : E7b, par le capteur, ou E7. Puis R5 et R8 avec le décalage lu au calage
    Calage caler(Mode mode) {
        const Point approche = xy_cale ? buse_rond : memorise_xy();
        // T183 : le point de la poche change à chaque calage (un feutre ne marque plus toujours le même endroit), pour les
        // trois modes : le capteur, la main et la gravité touchent tous la tôle là
        const uint8_t k = od3d_store().od3d_stylo_poche.get() % poche_points;
        od3d_store().od3d_stylo_poche.set(uint8_t((k + 1) % poche_points));
        const Point pz = point_poche(k);
        const Point q { approche.x + pz.x, approche.y + pz.y };
        const float z0 = z_depart_e7();
        float d = NAN; // dépassement, NaN : à caler à la main
        bool par_capteur = false;
        if (mode == Mode::gravite) {
            montrer(Etape::trajet);
            aller(q.x, q.y, z_gravite); // bague vide : rien ne dépasse sous la buse
            set_monte(true); // relecture R5 : il peut être mis avant « Stylo en place »
            if (attendre(Etape::gravite) != Reponse::valider) {
                return Calage::arret;
            }
            d = current_position.z;
        } else if (mode == Mode::capteur) {
            float z = 0;
            const Auto a = z_auto(q, z0, z);
            if (a == Auto::arret) {
                return Calage::arret;
            }
            if (a == Auto::premier) {
                return Calage::premier; // T185
            }
            if (a == Auto::ok) {
                d = z;
                par_capteur = true;
            }
        }
        if (std::isnan(d)) {
            // E8 : pointe au-dessus de la poche ; dépassement connu : 5 mm au-dessus du contact attendu, approche surveillée
            montrer(Etape::trajet);
            aller(q.x, q.y, z0);
            const float dc = depassement_connu();
            do_blocking_move_to_z(z_libre(dc), vitesse_z); // aucun stylo plausible n'y touche
            if (voir_demande() == Demande::second) { // « Arrêter » pendant le trajet : rien ne descend avant la réponse (n° 47)
                st_demande = 0;
                if (!attendre_reponse(false)) {
                    return Calage::arret;
                }
            }
            // Seconde relecture (R4) : cellule muette ou figée, pas d'approche toute seule : chaque pas est fait par l'utilisateur
            if (zero_en_l_air() && z_depart_z(dc) < current_position.z) {
                st_demande = 0;
                st_valeurs[0] = 0; // pas le texte du premier calage (T178)
                st_etape = Etape::auto_z; // « À la main » visible, « Arrêter » arrête d'abord la descente (R7)
                const xyz_pos_t cible { current_position.x, current_position.y, z_depart_z(dc) };
                const Fin f = mouvement_surveille(cible, vitesse_sure(limite(), seuil_contact()), seuil_contact(), limite());
                if (f == Fin::trop_fort) {
                    relever(remontee);
                    st_valeurs[0] = int16_t(std::lround(limite()));
                }
                if (f == Fin::arret || f == Fin::muet || (f == Fin::trop_fort && dire_trop_fort(false) != Reponse::valider)) {
                    return Calage::arret;
                }
            }
            Bornes b = bornes(q, q, e8_buse_z_min, true);
            const Reponse r = attendre(Etape::calage_z, &b);
            if (r == Reponse::arret) {
                return Calage::arret;
            }
            d = current_position.z;
            if (const Calage c = controler(d, r); c != Calage::ok) {
                return c;
            }
        } else if (const Calage c = controler(d); c != Calage::ok) {
            return c;
        }
        aller(current_position.x, current_position.y, std::max(current_position.z, d + rond_haut + survol)); // hors de la poche

        // X/Y, dépassement connu ; par le capteur, toujours (le stylo a peut-être bougé dans la bague : §4 du plan du 11/12)
        bool refaire = !xy_cale || par_capteur;
        if (xy_cale && !par_capteur) {
            const Reponse r = attendre(Etape::garder_xy);
            if (r == Reponse::arret) {
                return Calage::arret;
            }
            refaire = r == Reponse::second;
        }
        if (refaire && par_capteur) {
            const Auto b = xy_auto(approche, d);
            if (b == Auto::arret) {
                return Calage::arret;
            }
            refaire = b != Auto::ok;
            aller(current_position.x, current_position.y, std::max(current_position.z, d + rond_haut + survol)); // hors du rond
        }
        if (refaire) {
            // Dépassement connu : la pointe part 2 mm au-dessus du rond, et jamais sous son dessus + 0,5
            const Point p = memorise_xy();
            // Relecture D-F : jamais sous le plus haut dessus possible du rond (tolérance comprise)
            const float bas = d + rond_haut + rond_haut_tolerance;
            montrer(Etape::trajet);
            aller(p.x, p.y, bas + e7_au_dessus_du_rond);
            zero_en_l_air();
            const Point n = buse_au_rond_nominale; // R5 : la croix et le contrôle d'un centre confirmé, à 25 mm du nominal
            Bornes b = bornes({ n.x - plausible_aide_mm, n.y - plausible_aide_mm }, { n.x + plausible_aide_mm, n.y + plausible_aide_mm }, bas, false);
            for (;;) {
                if (attendre(Etape::calage_xy, &b) != Reponse::valider) {
                    return Calage::arret;
                }
                const Point v { current_position.x, current_position.y };
                if (plausible(v, plausible_aide_mm)) {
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
        // R4 : R5 et R8 d'abord : le toucher de la feuille se fait dans la boîte du dessin, un stylo trop court y amènerait
        // le carénage contre le cadre (force bornée, mais un choc)
        if (!atteinte_ok()) {
            return Calage::arret;
        }
        const float requis = degagement_requis(entree.boite, decalage_cale(buse_rond), tolerance_calee);
        if (const Calage c = controler(d, Reponse::valider, requis); c != Calage::ok) {
            return c;
        }
        if (par_capteur && lieu_z == LieuZ::feuille) { // T176 : la hauteur sur la feuille, une fois le X/Y calé
            if (const Calage c = caler_sur_feuille(d); c != Calage::ok) {
                return c;
            }
            if (const Calage c = controler(d, Reponse::valider, requis); c != Calage::ok) { // R7 à R9 avec la feuille (±1 mm)
                return c;
            }
        }
        depassement = d;
        od3d_store().od3d_stylo_depasse.set(uint16_t(std::lround(d * 100))); // le contact attendu du prochain calage
        return Calage::ok;
    }

    /// Fichier en mm de la feuille : logique = natif + décalages (la compensation de la dilatation de la buse de
    /// native_logical_offset() comprise) ; butées logicielles réduites à la boîte du dessin et à l'appui maximal. Le
    /// haut reste celui de la machine : monter n'est jamais dangereux, et la pause de Prusa descend le plateau de 50 mm
    bool poser_dessin() {
        const Decalages d = decalages(buse_rond, depassement);
        const Rect b = butees(entree, d);
        aller(b.x0, b.y0, z_pose(d)); // Z d'abord : la pointe quitte la poche ou le rond avant tout X/Y
        if (pointe_au_dessus(d, current_position.z) < survol - 0.01f || std::abs(current_position.x - b.x0) > 0.01f || std::abs(current_position.y - b.y0) > 0.01f) {
            marlin_server::print_abort(); // trajet pas fait (arrêt) : jamais de décalages posés pointe basse
            return false;
        }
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
        GcodeSuite::set_relative_mode(false); // G90 implicite (contrat)
        z_cale = true;
        return true;
    }

    /// STY-12 : les pas d'« Appui » (babysteps) décalent les moteurs sans changer la position connue : défaits avant le
    /// stylo suivant et à la fin, sinon ils s'ajoutent d'un stylo et d'une feuille à l'autre
    /// Marlin seul bouge l'axe et tient appui_donne : l'interface n'écrit que st_appui, le total voulu. Un appui touché
    /// pendant un changement de stylo ne peut plus laisser de pas dans les moteurs
    float appui_donne = 0;

    void donner_appui(float voulu) {
        if (voulu != appui_donne) {
            marlin_server::do_babystep_Z(appui_donne - voulu); // plus d'appui : la buse descend
            appui_donne = voulu;
        }
    }

    void defaire_appui() {
        st_appui = 0;
        donner_appui(0);
    }

    void restaurer() {
        if (!actif) {
            return;
        }
        defaire_appui();
        actif = false;
        if (sauve.pose) {
            sauve.pose = false;
            soft_endstop = sauve.butees;
            soft_endstops_enabled = sauve.butees_actives;
            position_shift = sauve.decalage;
            update_workspace_offset(X_AXIS);
            update_workspace_offset(Y_AXIS);
            update_workspace_offset(Z_AXIS);
            user_planner_settings_t s = planner.user_settings;
            s.max_feedrate_mm_s[X_AXIS] = sauve.vitesses_max.x;
            s.max_feedrate_mm_s[Y_AXIS] = sauve.vitesses_max.y;
            s.max_feedrate_mm_s[Z_AXIS] = sauve.vitesses_max.z;
            s.max_acceleration_mm_per_s2[X_AXIS] = sauve.accels_max[0];
            s.max_acceleration_mm_per_s2[Y_AXIS] = sauve.accels_max[1];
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
        st_trace = false;
        maj_sans_reprise();
    }

} // namespace

// ---- Interface ----

Vue vue() {
    return { st_etape, st_stylo, st_stylos, st_blanc, { st_valeurs[0], st_valeurs[1], st_valeurs[2], st_valeurs[3] }, st_force, st_couleur, st_bouge, st_bouts };
}

void appui_vers(float total) {
    st_appui = borner_appui(std::round(total / appui_pas) * appui_pas, 0); // donné aux moteurs par step()
}

uint8_t pression() {
    return st_pression;
}

void regler_pression(int8_t sens) {
    const uint8_t g = pression_visee(st_pression + sens * pression_pas_g, 0);
    st_pression = g;
    od3d_store().od3d_stylo_pression_g.set(g);
}

Mode mode() {
    return st_mode;
}

void changer_mode() {
    st_mode = Mode((uint8_t(st_mode.load()) + 1) % uint8_t(Mode::count));
}

float appui_total() {
    return st_appui;
}

bool trace() {
    return st_trace;
}

const char *nom() {
    return st_nom;
}

void demander(Etape montree, Demande d, int16_t centiemes) {
    st_demande = paquet_demande(uint8_t(montree), uint8_t(d), centiemes);
}

void decompte_vu() {
    st_vu = ticks_ms() | 1;
}

void arreter() {
    arret_voulu = true;
}

// ---- Codes M ----

void m2020(const Entree &e) {
    if (actif) {
        return; // un seul M2020 par fichier
    }
    const CodeM code_m;
    Garde garde; // relecture R1 : jamais de retour au fichier sans la mesure en file (ou le raccourci préparé)
    entree = e;
    actif = true;
    st_mode = Mode::capteur; // T170 : chaque travail part du calage automatique, quel que soit le choix du précédent
    set_porte_stylo(true); // le porte-stylo est là ; la vis aussi dès le premier stylo (T179 : règle de la porte hors du mode)
    blanc = xy_cale = z_cale = false;
    arret_porte = arret_choc = arret_muet = false; // le message d'un arrêt précédent : E1 fait retirer le stylo
    arret_voulu = false;
    st_blanc = false;
    st_stylo = 0;
    st_stylos = e.stylos;
    thermalManager.disable_all_heaters();
    maj_sans_reprise();

    // Raccourci « plusieurs feuilles » : origine Z connue et maillage d'une séance stylo, toujours dans Marlin
    const bool xy_connus = !axes_need_homing(_BV(X_AXIS) | _BV(Y_AXIS), AxisHomeLevel::full);
    bool raccourci = !axes_need_homing(_BV(Z_AXIS), AxisHomeLevel::full) && maillage_stylo
        && empreinte(&ubl.z_values[0][0], points) == maillage_empreinte && contient(zone_mesuree, zone_mesure(e.boite));
    if (raccourci) { // dessins enchaînés (§4 du plan du 11/12) : une seule question
        st_valeurs[0] = xy_connus; // sinon (veille, M2022 H1) : l'origine X/Y se refait, la question le dit (audit du 22/12, n° 46)
        const Reponse r = attendre(Etape::meme_base);
        if (r == Reponse::arret) {
            return;
        }
        raccourci = r == Reponse::valider;
    }
    if (!raccourci || !xy_connus || monte_) {
        if (attendre(Etape::retirer) != Reponse::valider) { // E1
            return;
        }
        set_monte(false);
    }
    if (!ouvrir_porte() || !refroidir()) { // porte ouverte pendant tout le travail, puis E2
        return;
    }
    // A1 : refermée pendant le refroidissement, la porte est attendue avant le premier mouvement (le plateau du raccourci) :
    // sinon STY-03 arrêtait tout au premier mouvement d'un code M
    if (porte() == DoorSensor::State::door_closed && !attendre_porte(Etape::porte_ouvrir)) {
        return;
    }
    if (raccourci && xy_connus) {
        garde.fait = true;
        preparer();
        return;
    }
    if (raccourci) {
        montrer(Etape::trajet);
        do_blocking_move_to_z(z_echange, vitesse_z); // base et feuille restent : plateau baissé avant l'origine X/Y
    } else if (attendre(Etape::vider) != Reponse::valider) { // E3 : Z se palpe en (240 ; 10)
        return;
    } else {
        // Mesure du plateau : seulement là où la pointe va, quelques points majeurs (stylo_math::choisir)
        maillage_stylo = false;
        zone_mesuree = zone_mesure(e.boite); // la poche du calage Z comprise (relecture D-E)
        mesure_x = choisir(colonne_x, zone_mesuree.x0, zone_mesuree.x1);
        mesure_y = choisir(lignes_y(), zone_mesuree.y0, zone_mesuree.y1);
        point_suivant = 0;
        od3d::mesh_memory::on_probed(false, false, false); // le maillage gardé (F44) ne reçoit pas ces points
    }
    mesure_complete = raccourci;
    origine_impression = false; // A1 : l'origine mise en file part plus tard ; porte fermée d'ici là, elle l'attendra
    // Rien d'imbriqué : origine et palpage en file d'injection, avant les lignes du fichier ; M2020 S2 suit (E4)
    st_etape = Etape::mesure;
    garde.fait = raccourci ? marlin_server::inject(GCodeLiteral { gcode_origine_xy }) : marlin_server::inject(GCodeLiteral { gcode_mesure }); // file pleine : arrêt
}

/// Mesure ratée ou arrêtée (STY-08) : jamais reprise, ni par le raccourci « plusieurs feuilles »
static void mesure_ratee() {
    maillage_stylo = false;
    mesure_complete = false;
    if (!marlin_server::aborting_or_aborted()) {
        marlin_server::print_abort();
    }
}

void m2020_point() {
    const CodeM code_m;
    if (!actif || st_etape != Etape::mesure) {
        return;
    }
    if (arret() || ubl.g29_probing_failed) {
        mesure_ratee();
        return;
    }
    if (point_suivant >= mesure_x.n * mesure_y.n) {
        mesure_complete = true;
        if (!marlin_server::inject(GCodeLiteral { gcode_remplir })) {
            mesure_ratee();
        }
        return;
    }
    // Ligne par ligne, en serpentin
    const uint8_t j = point_suivant / mesure_x.n, i = point_suivant % mesure_x.n;
    const uint8_t kx = mesure_x.k[j % 2 ? mesure_x.n - 1 - i : i], ky = mesure_y.k[j];
    ++point_suivant;
    if (!marlin_server::inject(GCodeLiteral { palper_colonne[kx], unified_bed_leveling::mesh_index_to_ypos(GRID_BORDER + GRID_MAJOR_STEP * ky) - 1 })) {
        mesure_ratee();
    }
}

void m2020_vis() {
    if (!actif && !monte_ && !fichier_stylo && impression_3d && vis_montee()) {
        st_valeurs[0] = 0; // avant la chauffe : pas « Buse chaude »
        (void)retirer_vis(); // arrêt, ou 10 min sans réponse : l'impression s'arrête
    }
}

void m2020_suite() {
    const CodeM code_m;
    if (!actif || st_etape != Etape::mesure) {
        return;
    }
    // Un arrêt vide la file des lignes, pas la suite injectée : M2020 S2 arrive quand même (STY-08)
    if (arret() || ubl.g29_probing_failed || !mesure_complete || !ubl.mesh_is_valid()) {
        mesure_ratee();
        return;
    }
    preparer();
}

void m2021(uint8_t stylo, uint8_t stylos, const char *n, uint32_t couleur, int32_t q, float x, float y) {
    Garde garde; // relecture R1 : jamais de retour au fichier sans poser_dessin() réussi
    if (!actif || !sauve.pose) {
        return; // sans M2020 réussi : rien
    }
    const CodeM code_m;
    // T187 : nos calages à l'accélération du mode, comme avant (pas à celle du stylo d'avant, jusqu'à 10 000 mm/s²) ;
    // celle du fichier revient pour le tracé, et le M204 P T écrit après ce M2021 vaut jusqu'aux limites de la machine.
    // Un arrêt en route : restaurer() remet celle d'avant M2020
    const float accel_fichier = planner.user_settings.acceleration, trajet_fichier = planner.user_settings.travel_acceleration;
    poser_accel(acceleration, acceleration);
    st_trace = false;
    strlcpy(st_nom, n, sizeof(st_nom));
    st_couleur = couleur;
    st_stylo = stylo;
    st_stylos = stylos;
    st_pression = pression_visee(q, od3d_store().od3d_stylo_pression_g.get());
    souplesse = NAN;
    point_z = { x, y };
    lieu_z = lieu_calage_z(entree.boite, x, y); // T176 : la feuille, ou la poche (anciens fichiers, point faux)
    if (lieu_z == LieuZ::poche && !(std::isnan(x) && std::isnan(y))) {
        SERIAL_ECHOLNPAIR("pen M2021 X Y outside the drawing box, pocket used: ", x, " ", y);
    }
    soft_endstop = sauve.butees; // nos trajets sortent de la boîte du dessin
    probe_offset.z = 0; // Live Z remis à 0 à chaque stylo, comme Prusa à chaque impression
    marlin_vars().z_offset = 0;
    defaire_appui();
    aller_echange();
    if (monte_ && !blanc && attendre(Etape::retirer_n) == Reponse::valider) { // E10 : stylo précédent
        set_monte(false);
    }
    // Calage par le capteur : référence bague vide, tête immobile, juste avant (la cellule dérive en quelques minutes)
    const Serie vide = st_mode == Mode::capteur && !blanc && !monte_ ? peser(poids_mesure_ms) : Serie {};
    bool reprise = false; // T185 : stylo pas senti où on l'attendait : test du doigt et premier calage, sans repasser par E6
    for (;;) {
        if (arret()) {
            return;
        }
        aller_echange(); // retour d'un refus : la pointe se règle à l'échange
        if (!blanc) {
            // STYLO-1 : la vis se serre avant « Stylo en place ». Le doute est mémorisé dès l'affichage (une coupure de courant
            // le laisse, step() le relit au démarrage) ; monte_ attend la réponse : gravité et essai à blanc veulent une bague vide
            od3d_store().od3d_stylo_monte.set(true);
        }
        const Reponse r = reprise ? Reponse::valider : attendre(Etape::monter); // E6
        if (r == Reponse::arret) {
            set_monte(monte_ || !blanc); // peut-être vissé : E12
            return;
        }
        if (blanc || r == Reponse::second) {
            if (!blanc) { // essai à blanc, bague vide confirmée : buse 65 mm au-dessus de la feuille, au calage mémorisé
                const Reponse vide = attendre(Etape::essai_vide);
                if (vide == Reponse::arret) {
                    set_monte(true); // STYLO-1 : bague vide pas confirmée
                    return;
                }
                if (vide == Reponse::second) {
                    continue; // retour à « Stylo i sur n »
                }
                set_monte(false); // bague vide, l'utilisateur vient de le dire : plus de stylo à retirer (audit du 22/12, n° 121)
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
        Mode mode = st_mode; // capteur, sauf autre choix sur « Stylo i sur n » pendant ce travail (T170)
        if (mode != Mode::gravite) {
            set_monte(true);
        } else if (monte_) { // par gravité, la tête va au-dessus de la poche bague vide (un stylo resté y toucherait)
            if (attendre(Etape::vider_bague) != Reponse::valider) {
                return;
            }
            set_monte(false);
        }
        if (mode == Mode::capteur && vide.n > 0 && !reprise) { // le poids du stylo est seulement montré : il ne prouve rien (STY-01)
            if (!patienter(poids_pose_ms)) {
                return;
            }
            const Poids p = detecter(vide, peser(poids_mesure_ms), loadcell.GetScale());
            if (p.detecte) {
                st_valeurs[0] = int16_t(std::lround(std::min(p.poids_g, 9999.f)));
                st_etape = Etape::detecte;
                if (!patienter(poids_affiche_ms)) {
                    return;
                }
                if (Demande(prendre_demande().demande) == Demande::second) { // STYLO-5 : « Arrêter » : rien ne bouge avant la réponse
                    if (!attendre_reponse(false)) {
                        return;
                    }
                    continue; // « Non » : « Stylo i sur n » (la tête est déjà à l'échange)
                }
            }
        }
        // Stylo monté ; mémorisé, et refait à chaque premier calage (C1 : la pièce a peut-être changé, et ce calage n'a que
        // la cellule et Z 7 pour borner sa course)
        if (mode == Mode::capteur && (!od3d_store().od3d_stylo_doigt.get() || !depassement_valide(depassement_connu()))) {
            const Auto a = tester_doigt();
            if (a == Auto::arret) {
                return;
            }
            if (a == Auto::ok) {
                od3d_store().od3d_stylo_doigt.set(true);
            } else {
                mode = Mode::main;
            }
        }
        const Calage c = caler(mode);
        if (c == Calage::arret) {
            return;
        }
        if (c == Calage::ok) {
            break;
        }
        reprise = c == Calage::premier;
    }
    montrer(Etape::trajet);
    garde.fait = poser_dessin(); // pointe à 14 mm au-dessus du coin (xmin ; ymin), retour au fichier
    poser_accel(accel_fichier, trajet_fichier);
    st_etape = Etape::aucune;
    st_appui = 0; // touché pendant le guide : pas pour ce stylo
    st_trace = true;
}

void m2022(bool limites) {
    if (!actif) {
        return;
    }
    const CodeM code_m;
    if (limites) {
        // T187f (relecture S2) : des pas ont pu sauter sans choc détecté. X et Y passent à « origine imprécise » : le
        // raccourci « plusieurs feuilles » refait alors E1 et G28 X Y (xy_connus), qui les remet à « précise ». Sur la
        // CORE One, rien d'autre ne demande « précise » (changeur d'outil et parcage précis : INDX seulement)
        axes_home_level[X_AXIS] = std::min(axes_home_level[X_AXIS], AxisHomeLevel::imprecise);
        axes_home_level[Y_AXIS] = std::min(axes_home_level[Y_AXIS], AxisHomeLevel::imprecise);
    }
    if (sauve.pose) {
        soft_endstop = sauve.butees;
        aller(echange.x, echange.y, z_echange);
    }
    restaurer();
    st_valeurs[0] = monte_; // essai sans stylo : seule la vis est peut-être là (audit du 22/12, n° 121)
    if ((monte_ || vis_montee()) && attendre(Etape::fin) == Reponse::valider) { // E11 : « Retirez le stylo et sa vis. »
        set_monte(false);
        set_vis(false); // T179 : une seule confirmation pour les deux ; sans vis, une impression 3D part porte fermée
    }
    if (attendre(Etape::garder_porte_stylo) == Reponse::second) { // « Non » : retiré, la porte peut se fermer
        set_porte_stylo(false);
    }
    st_etape = Etape::aucune;
}

// ---- Crochets ----

void step() {
    static bool lu = false;
    if (!lu) { // od3d_store est lu au démarrage, avant les tâches
        lu = true;
        set_monte(od3d_store().od3d_stylo_monte.get());
        porte_stylo_ = od3d_store().od3d_porte_stylo.get();
        vis_ = od3d_store().od3d_stylo_vis.get();
    }
    if (actif && (Temperature::degTargetHotend(0) > 0 || Temperature::degTargetBed() > 0)) {
        thermalManager.disable_all_heaters(); // seule action thermique : couper
    }
    if (actif && st_trace) {
        donner_appui(st_appui);
    }
    if (actif && z_cale) {
        soft_endstops_enabled = true; // un M211 S0 du fichier ne lève pas les butées du dessin
    }

    // Mode stylo, ou vis du stylo montée (T179), porte fermée : rien ne va à moins de zone_avant_porte de l'avant (butée
    // logicielle, pour tout ce qui bouge axes connus : parcages de Prusa compris). Porte-stylo seul : rien, il ne touche pas
    const bool fermee = (actif || vis_montee()) && porte() == DoorSensor::State::door_closed;
    const bool imprime = marlin_server::is_printing() && !marlin_server::aborting_or_aborted();
    if (fermee) {
        brider();
        // STY-03 : mode stylo, porte fermée pendant un de nos trajets : arrêt net (arreter_porte). STY-09 : pendant
        // l'origine et la mesure du plateau (E4) aussi, même entre deux mouvements : l'origine Y se prendrait sur la porte,
        // des points seraient palpés ailleurs qu'à leur place. T172 : pendant le tracé (et sa pause), seulement si la tête
        // ou un mouvement déjà parti est dans la zone avant ; sinon le tracé continue, et un mouvement qui y entrerait
        // attend la porte (avant_butees)
        if (actif && imprime && (arret_porte || (porte_fermee_stable() && doit_arreter()))) { // C6 : arrêt net sur une fermeture stable
            arreter_porte();
        }
        // T179 : plus de pause ni d'arrêt porte fermée pour une impression 3D (T175 c, B2) : la vis est retirée avant son
        // origine (refuse_origine), et le porte-stylo seul ne touche pas la porte
    } else {
        debrider();
    }
    // A3 : l'arrêt de Prusa ne prend pas pendant une pause ou une reprise en cours (print_abort, marlin_server.cpp) : refait à
    // chaque tour jusqu'à ce qu'il prenne, même porte rouverte entre-temps ; sinon le planificateur reste bloqué par le
    // quick_stop (seuls Aborting_WaitIdle et STOPPED le relancent) et tout mouvement suivant est refusé
    if (actif && imprime && (arret_porte || arret_voulu)) {
        marlin_server::print_abort();
        // STYLO-3 : « Arrêter » du guide, ou un M2021 raté (Garde), pendant une mise en pause demandée à distance (le guide
        // annonce Printing) : print_abort() n'y prend pas. Arrêt net comme pour la porte : le guide rend la main tout de suite
        // (arret()), aucune ligne du fichier ne bouge sans les décalages, et la pause prend entre deux G-codes, puis l'arrêt.
        // Jamais pendant une origine (Prusa l'attend aussi, Aborting_Begin) : au tour suivant
        if (arret_voulu && !marlin_server::aborting_or_aborted() && !planner.draining() && marlin_vars().gcode_command.get() != marlin_server::Cmd::G28) {
            SERIAL_ECHOLNPGM("pen mode: stop requested while pausing, quick stop");
            planner.quick_stop();
        }
    }
    // STY-13 : une impression normale ne part pas, stylo monté, porte ouverte ou non (le G-code de départ chauffe la buse
    // avant son origine) ; arrêtée au premier tour, E12 dit pourquoi. Porte-stylo seul (sans stylo) : elle part si
    // « Impressions 3D avec le porte-stylo » est à Oui (T175, B1) ; à Non, refusée comme avant T175 (STY-10)
    if (controle_depart && !fichier_stylo && imprime && (monte_ || (porte_stylo_ && !impression_3d))) {
        refus_impression = !monte_; // stylo monté : E12, qui suit seul
        marlin_server::print_abort();
    }
    if (marlin_server::is_printing()) {
        controle_depart = false;
    }

    // Hors impression : E12 (stylo peut-être monté), puis le refus porte fermée
    if (actif || marlin_server::is_printing()) {
        return;
    }
    if (const int8_t d = declare.exchange(-1); d >= 0) {
        set_porte_stylo(d);
    }
    const Etape voulue = arret_porte ? Etape::arret_porte
        : arret_vis                  ? Etape::arret_vis
        : arret_choc                 ? Etape::arret_choc
        : arret_muet                 ? Etape::arret_capteur
        : monte_                     ? Etape::monte
        : refus_impression           ? Etape::refus_impression
        : refus_porte                ? Etape::porte_stylo
                                     : Etape::aucune;
    if (voulue == Etape::aucune) {
        return;
    }
    if (st_etape != voulue) {
        st_demande = 0;
        st_valeurs[0] = int16_t(monte_.load()); // STYLO-6 : arrêt sur la porte ou un choc sans stylo monté (origine, essai sans stylo) : rien à retirer
        st_etape = voulue;
        return;
    }
    const Demande d = Demande(prendre_demande().demande);
    if ((voulue == Etape::monte || voulue == Etape::arret_porte || voulue == Etape::arret_choc || voulue == Etape::arret_capteur) && d == Demande::valider) {
        set_monte(false);
        arret_porte = arret_choc = arret_muet = false;
        st_etape = Etape::aucune;
    } else if (voulue == Etape::arret_vis && d == Demande::valider) {
        arret_vis = false; // pas de stylo en impression 3D : rien à retirer
        st_etape = Etape::aucune;
    } else if (voulue == Etape::porte_stylo && (d == Demande::valider || d == Demande::second)) {
        if (d == Demande::second) {
            set_vis(false); // T179 : « C'est fait », la vis est retirée : plus de règle de la porte
        }
        refus_porte = false;
        st_etape = Etape::aucune;
    } else if (voulue == Etape::refus_impression && (d == Demande::valider || d == Demande::second)) {
        if (d == Demande::second) {
            set_porte_stylo(false); // « Je l'ai retiré »
        }
        refus_impression = false;
        st_etape = Etape::aucune;
    }
}

void declarer_porte_stylo(bool monte) {
    declare = monte;
}

void on_print_start(bool stylo) {
    restaurer();
    fichier_stylo = stylo;
    controle_depart = true; // stylo monté (STY-13), ou porte-stylo et impressions 3D coupées (STY-10) : refusée au premier tour
    impression_3d = od3d_store().od3d_porte_stylo_3d.get(); // B1 : changé pendant une impression, il vaut pour la suivante
    origine_impression = false;
    // A4 : les refus d'une impression d'avant (relancée depuis Connect sans « Ok » à l'écran) ne valent pas pour celle-ci,
    // et leur message se ferme : il restait par-dessus l'écran d'impression, sans « Arrêter », « Ok » sans effet. Un stylo
    // peut-être monté (arret_porte, arret_choc, monte_) le reste : STY-13 arrête cette impression, puis E12 revient. Sans
    // stylo, l'impression se fait : le message d'un tracé d'il y a des heures ne revient pas après elle (audit du 22/12, n° 122)
    if (!monte_) {
        arret_porte = arret_choc = arret_muet = false;
    }
    refus_porte = refus_impression = arret_vis = false;
    if (hors_impression(st_etape)) {
        st_etape = Etape::aucune;
    }
    // R-b : impression 3D, porte-stylo et vis montés : la vis est demandée avant tout le G-code de départ, qui chauffe la
    // buse avant son origine. M2020 S4 en file d'injection : GCodeQueue::advance() la sert avant toute commande en file
    // (M1994 A du PA, M109 du MMU, mis en file à ce même départ) et toute ligne du fichier. File d'injection pleine : la
    // question vient dans G28, buse chaude, et le dit (refuse_origine)
    if (!stylo && !monte_ && porte_stylo_ && impression_3d && vis_) {
        (void)marlin_server::inject(GCodeLiteral { "M2020 S4" });
    }
    if (!stylo) {
        maillage_stylo = false; // une impression normale palpe son plateau
    }
}

void on_print_end() {
    restaurer();
    fichier_stylo = false;
    origine_impression = false;
    st_etape = Etape::aucune; // E12 ensuite si un stylo est monté (step)
}

bool fichier() {
    return fichier_stylo;
}

bool refuse_origine() {
    if (actif && !monte_ && en_gcode()) {
        // T171 : l'origine du travail au stylo (mise en file par M2020) attend la porte, puis part seule après le décompte :
        // l'origine Y se fait tout à l'avant, porte fermée la vis du stylo taperait la porte et l'origine serait fausse.
        // Rien n'a encore bougé (début de G28_no_parser). Seulement dans un G-code de l'impression (en_gcode) ; un appel de
        // la boucle de Prusa (parcage, reprise) est refusé plus bas, comme avant
        if (porte() == DoorSensor::State::door_closed) {
            SERIAL_ECHOLNPGM("pen mode and door closed: homing waits for the door");
            if (!attendre_porte(Etape::porte_ouvrir)) {
                return true; // arrêt pendant l'attente
            }
        }
        origine_impression = true;
        return false;
    }
    if (!actif && !monte_ && !fichier_stylo && en_gcode() && impression_3d && vis_montee()) {
        st_valeurs[0] = 1; // R-b, repli (M2020 S4 pas passé) : après la chauffe du G-code de départ, « Buse chaude »
        if (!retirer_vis()) {
            return true; // T179 : arrêt, ou vis pas retirée en 10 min (l'impression est arrêtée)
        }
    }
    // Hors d'un G-code de l'impression : vis du stylo montée et porte fermée, refusée (T179 : porte-stylo seul, permise)
    const bool porte_fermee = (actif || vis_montee()) && porte() == DoorSensor::State::door_closed;
    if (!monte_ && !porte_fermee) {
        return false;
    }
    if (monte_) {
        SERIAL_ECHOLNPGM("pen mounted: homing refused");
    } else {
        SERIAL_ECHOLNPGM("pen screw and door closed: homing refused");
        refus_porte = true;
    }
    if (marlin_server::is_printing() && !marlin_server::aborting_or_aborted()) {
        marlin_server::print_abort();
    }
    return true;
}

bool attend_utilisateur() {
    switch (st_etape.load()) {
    // Un bouton à presser, un geste à faire : le travail ne repart pas sans l'utilisateur
    case Etape::retirer:
    case Etape::vider:
    case Etape::base:
    case Etape::monter:
    case Etape::calage_xy:
    case Etape::garder_xy:
    case Etape::calage_z:
    case Etape::retirer_n:
    case Etape::fin:
    case Etape::refus_haut:
    case Etape::refus_atteinte:
    case Etape::refus_rond:
    case Etape::refus_court:
    case Etape::refus_degagement:
    case Etape::refus_long:
    case Etape::refus_capteur:
    case Etape::refus_refaire:
    case Etape::porte_ouvrir:
    case Etape::porte_fermee:
    case Etape::garder_porte_stylo:
    case Etape::doigt:
    case Etape::refus_pression:
    case Etape::trop_fort:
    case Etape::trop_agite:
    case Etape::cellule_ecartee:
    case Etape::refus_course:
    case Etape::gravite:
    case Etape::vider_bague:
    case Etape::essai_vide:
    case Etape::meme_base:
    case Etape::retenu:
    case Etape::retirer_vis:
    case Etape::refus_feuille:
    case Etape::placer_rond:
        return true;
    // Ce qui avance seul (refroidissement, origine et mesure, calages automatiques, décompte), et les messages montrés
    // hors impression (aucun travail n'attend : une impression à distance reste possible)
    default:
        return false;
    }
}

bool arret_sur_choc() {
    if (!actif) {
        return false;
    }
    SERIAL_ECHOLNPGM("pen mode: crash, stop");
    arret_choc = true;
    return true;
}

bool refuse_palpage() {
    if (!monte_) {
        return false;
    }
    SERIAL_ECHOLNPGM("pen mounted: probing refused");
    if (marlin_server::is_printing() && !marlin_server::aborting_or_aborted()) {
        marlin_server::print_abort();
    }
    return true;
}

bool refuse_babystep() {
    if (actif) {
        SERIAL_ECHOLNPGM("pen mode: M290 refused");
    }
    return actif;
}

bool refuse_reprise() {
    return (actif || vis_montee()) && porte() == DoorSensor::State::door_closed; // T179 : porte-stylo seul, permise
}

bool reprise_attend_porte() {
    return (actif || vis_montee()) && buddy::door_sensor().state() == DoorSensor::State::door_closed;
}

void avant_butees(float y) {
    static bool attente = false; // STYLO-1 : la levée et la repose de l'attente ci-dessous repassent par ici
    if (bride && (porte() != DoorSensor::State::door_closed || !(actif || vis_montee()))) {
        // La porte vient de s'ouvrir, ou la vis d'être retirée (T179), et step() ne l'a pas encore vu : la butée avant ne
        // rogne pas ce mouvement
        debrider();
    }
    // T172 : seulement pour un G-code du tracé (en_gcode : idle() y traite l'arrêt) ; jamais pour un trajet de la boucle
    // de Prusa (parcage, reprise), qui ne peut pas attendre : la butée le borne, et step() juge ce qui est parti
    if (actif && st_trace && !en_code_m && !attente && en_gcode() && porte() == DoorSensor::State::door_closed && !arret()) {
        // y_en_vol() avant que fin_y ne prenne ce mouvement ; son départ est la tête de file
        switch (decider_porte(y_en_vol(), std::min(Planner::position_float.y, y), y_porte)) {
        case Porte::arreter: { // la porte s'est fermée sur un départ déjà dans la zone (step() ne l'avait pas encore vue)
            // STYLO-1 : fermée depuis moins de 30 ms (C6 ; R8 : peut-être une lecture parasite), le filtre tranche d'abord, sans
            // rien bouger de neuf : idle(), où step() arrête net si elle reste fermée (doit_arreter : tête dans la zone)
            const uint32_t debut = ticks_ms();
            while (!porte_fermee_stable() && porte() == DoorSensor::State::door_closed && !arret() && ticks_diff(ticks_ms(), debut) < 2 * porte_stable_ms) {
                idle(true);
            }
            if (arret()) {
                break; // arrêté net pendant l'attente : ce mouvement est refusé par le planificateur (draining)
            }
            if (porte() != DoorSensor::State::door_closed) {
                debrider(); // lecture parasite, porte vue ouverte : ce mouvement part, sans être rogné
                break;
            }
            if (porte_fermee_stable()) {
                arreter_porte(); // ce mouvement est ensuite refusé par le planificateur, qui se vide (draining)
                break;
            }
            // C6 : capteur qui hésite encore (ni fermée stable, ni ouverte) : ce mouvement attend comme pour la zone ; si la
            // porte reste fermée, step() arrête net pendant l'attente (la file finit dans la zone), sinon il repart après le
            // décompte
            [[fallthrough]];
        }
        case Porte::attendre: { // la file (hors de la zone) se finit pendant « Rouvrez la porte », puis il part seul
            // R5 : la file finie, la pointe se lève (rien ne reste posé sur le papier pendant l'attente), puis, porte rouverte
            // et décompte passé, elle se repose au même endroit avant ce mouvement. STYLO-1 : ces deux mouvements en Z
            // repassent par ici sans rien décider (attente) : venus de « arreter », tête dans la zone, ils y retombaient, un
            // niveau de pile de plus à chaque fois, file vide, jusqu'aux 30 ms. step() juge pendant eux et pendant l'attente
            // (arrêt net si la porte reste fermée et la tête dans la zone) ; la position revient exacte, ce mouvement part d'elle.
            // Pile de Marlin (5 440 o) : la file est vidée d'abord, ici (synchronize : 16 o avant idle()) ; sinon, file
            // pleine, le relevé attendrait une place dans idle() au fond de la planification imbriquée (prepare_move_to et
            // buffer_segment une seconde fois : 240 o de plus que l'attente d'un G1, .su de la CI 49124336975)
            planner.synchronize();
            const float z = current_position.z;
            // C2 : porte refermée pendant la repose (step() a remis la butée) : on recommence, lever puis « Rouvrez la
            // porte » ; sinon la butée rognait ce trait sans rien dire. Arrêt pendant l'attente : refusé, comme le mouvement
            attente = true;
            do {
                do_blocking_move_to_z(z + levee_attente, vitesse_z);
                if (!attendre_porte(Etape::porte_fermee) || arret()) {
                    break;
                }
                do_blocking_move_to_z(z, vitesse_z);
            } while (porte() == DoorSensor::State::door_closed && !arret());
            attente = false;
            break;
        }
        case Porte::continuer:
            break;
        }
    }
    // A3 : le but tel que apply_motion_limits va le borner, juste après (NOLESS puis NOMORE, Y connu) : un mouvement ramené
    // à la butée avant ne va pas dans la zone, y_en_vol() ne doit pas le compter dedans
    fin_y = soft_endstops_enabled && !axes_need_homing(_BV(Y_AXIS)) ? std::min(std::max(y, soft_endstop.min.y), soft_endstop.max.y) : y;
}

static_assert(buse_ventilateur_c == HEATBREAK_FAN_ALWAYS_ON_NOZZLE_TEMPERATURE, "T180 : seuil de Prusa (Configuration_COREONE.h)");

bool ventilateur_eteint_g29(uint8_t pwm_voulu) {
    return stylo_math::ventilateur_eteint_g29(actif, pwm_voulu, Temperature::degHotend(0));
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
