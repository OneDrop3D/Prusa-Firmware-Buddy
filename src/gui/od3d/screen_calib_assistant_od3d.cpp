/// @file
#include "screen_calib_assistant_od3d.hpp"
#include "confirm_od3d.hpp"
#include "accelerometer_guide_od3d.hpp"
#include "assistant_flow_od3d.hpp"
#include "gesture_od3d.hpp"

#include "menu_od3d.hpp" // section_tab
#include "screen_damping_od3d.hpp"
#include "screen_fan_response_od3d.hpp"
#include "screen_shaper_od3d.hpp"
#include "screen_speed_map_od3d.hpp"
#include <option/has_indx.h>
#include <option/has_loadcell.h>
#include <option/has_mmu2.h>
#if HAS_LOADCELL() && HAS_MMU2() // série « Chauffe » : pas sur l'INDX
    #include "screen_e_jump_od3d.hpp"
    #include "screen_mmu_speed_od3d.hpp"
    #include "screen_mpc_od3d.hpp"
    #include "screen_nozzle_expansion_od3d.hpp"
    #include "screen_pa_od3d.hpp"
    #include "screen_ptfe_od3d.hpp"
    #include "screen_skew_od3d.hpp"
    #include "screen_spool_calib_od3d.hpp"
    #include <feature/od3d/e_jump_od3d.hpp>
    #include <feature/od3d/mmu_speed_od3d.hpp>
    #include <feature/od3d/mpc_control_od3d.hpp>
    #include <feature/od3d/nozzle_expansion_od3d.hpp>
    #include <feature/od3d/pa_od3d.hpp>
    #include <feature/od3d/spool_calib_od3d.hpp>
#endif
#if HAS_INDX()
    #include <selftest_snake_config.hpp> // docks et décalages des outils du serpent de Prusa
#endif

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <span>
#include <utility>
#include <client_response.hpp>
#include <common/marlin_vars.hpp>
#include <config_store/store_instance.hpp>
#include <feature/od3d/calib_assistant_od3d.hpp>
#include <feature/od3d/damping_od3d.hpp>
#include <feature/od3d/fan_response_od3d.hpp>
#include <feature/od3d/live_od3d.hpp>
#include <feature/od3d/sleep_od3d.hpp>
#include <feature/od3d/speed_map_od3d.hpp>
#include <feature/od3d/vibration_od3d.hpp>
#include <filament.hpp>
#include <Marlin/src/feature/input_shaper/input_shaper_config.hpp>
#include <option/has_attachable_accelerometer.h>
#include <option/has_hotend_type_support.h>
#include <sound.hpp>
#include <tool_index.hpp>
#include <time_tools.hpp>
#include <timing.h>
#include <ctime>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <ScreenHandler.hpp>
#include <window_msgbox.hpp>

namespace od3d {

namespace assistant = calib_assistant;
using calib_registry::Accelerometer;
using calib_registry::Entry;
using calib_registry::Result;
using calib_registry::Test;
using calib_registry::test_bit;
using calib_registry::entries;

namespace {

    static_assert(assistant_pages(entries.size()) == 3, "draw_assistant écrit « 1/3 », « 2/3 » et « 3/3 »");
    using Mark = AssistantModel::Mark;

    constexpr uint8_t tag_a = tag_foot;
    constexpr uint8_t tag_b = tag_foot + 1;
    constexpr uint8_t tag_c = tag_foot + 2;
    constexpr uint8_t tag_turn = tag_body + AssistantModel::cells;

    /// NAV-20 : comme le guide du stylo (C5), les boutons du pied ne répondent qu'au bout de ce temps après un changement
    /// d'étape : « C'est fait » (chaussette retirée) puis « Continuer » au même endroit, un double appui validait les deux
    constexpr uint32_t foot_guard_ms = 400;
    uint32_t stage_shown_ms = 0; ///< ticks_ms() du dernier changement des boutons du pied

    enum class Stage : uint8_t {
        idle,
        propose, ///< calibrations à faire, durée (depuis le menu, ou une fois au démarrage : flow.boot)
        ask_accel, ///< « Avez-vous un accéléromètre ? »
        cooling, ///< buse sous 40 °C (ventilateur), origine, buse au centre (M1989 H)
        sock_off, ///< « Retirez la chaussette en silicone » (buse avec chaussette seulement)
        attach, ///< « Fixez l'accéléromètre » ; Continuer le vérifie (M1989 A). Ou sa pose est mauvaise (mount_failed) : Réessayer
        checking,
        rehome, ///< origine perdue en attendant : retirer l'accéléromètre, la refaire
        accel_run, ///< série des tests à l'accéléromètre
        detach, ///< « Retirez l'accéléromètre » (et remettez la chaussette) : rien ne chauffe avant « C'est fait »
        bed, ///< « Plateau vide et propre ? »
        cell_run, ///< MPC et mesures par bobine
        bed_full, ///< série en pause : plus de place sur le plateau, à nettoyer (M1989 C)
        summary,
    };

    /// L'assistant, gardé hors de l'écran : il survit à sa fermeture (sous-écran, onglet, pastille)
    struct Flow {
        Stage stage = Stage::idle;
        bool boot = false; ///< ouvert seul au premier démarrage d'un firmware aux calibrations nouvelles : sa ligne de texte
        /// « Calibration rapide » (demande du 08/12) : seulement les essentielles, à la suite (un seul bouton) ; sinon
        /// toutes, par série (Calibrations avancées › « Toutes les calibrations »)
        bool quick = true;
        uint32_t extra = 0; ///< calibration rapide ouverte pour un test avancé (ligne du menu) : sa tuile en plus
        bool cancelled = false;
        bool check_failed = false; ///< l'accéléromètre n'a pas répondu à la dernière vérification
        bool mount_failed = false; ///< sa pose (M2005) vient d'échouer, il est encore sur la buse (audit du 22/12, n° 33)
        uint32_t session = 0; ///< tests de cette session (affichés au bilan ; décochés : « passé »)
        uint32_t mask = 0; ///< tests encore à lancer ; dans la proposition : les tests cochés
        uint32_t offered = 0; ///< proposition : les tests cochés d'office
        uint32_t started = 0; ///< tests envoyés à Marlin (leur résultat compte)
        uint16_t runs_at_start = 0;
        uint16_t checks_at_request = 0;
        uint8_t skip_index = 0xff; ///< étape passée (« Passer »), redemandé tant qu'elle n'a pas commencé
        uint16_t skip_runs = 0; ///< série de cette étape
        uint8_t page = 0; ///< page des tuiles : gardée au retour de l'écran d'un test (audit du 22/12, n° 99)
        bool summary_seen = false; ///< bilan montré : sa page est choisie (n° 98), une nouvelle proposition peut le remplacer (n° 29)
    };
    Flow flow;

    uint32_t accel_tests() {
        // INDX : les ventilateurs ne mesurent que leurs vibrations, par l'accéléromètre de la tête prise (M2001 V)
        return (calib_registry::needs_mask(calib_registry::accelerometer) | (HAS_INDX() ? test_bit(Test::fan_response) : 0u)) & calib_registry::automatic_mask();
    }

    uint32_t bed_tests() {
        return calib_registry::needs_mask(calib_registry::empty_bed) & calib_registry::automatic_mask();
    }

    /// Les deux séries lancées séparément (retour du 23/11) : « Accéléromètre », à froid, et « Chauffe »
    uint32_t cold_tests() {
        return calib_registry::series_tests(false);
    }
    uint32_t heat_tests() {
        return calib_registry::series_tests(true);
    }

    /// Tests montrés et proposés : les essentielles en calibration rapide, toutes sinon
    uint32_t scope() {
        if (flow.boot) {
            return flow.offered; // retour du 18/12 : au démarrage, seulement les calibrations à faire
        }
        return flow.quick ? (calib_registry::essential_mask() | flow.extra) : ~uint32_t(0);
    }

    uint32_t tests_to_offer() {
        const auto records = assistant::records();
        return calib_registry::proposed(assistant::context(), records) & scope();
    }

    /// Tuile n → indice dans entries. Calibration rapide : seulement les essentielles qui ont un sens ici, côte à côte ;
    /// sinon toutes, à leur place. Rend le nombre de tuiles montrées
    std::array<uint8_t, calib_registry::max_tests> tile_entry {};
    size_t map_tiles(const calib_registry::Context &ctx) {
        size_t n = 0;
        for (size_t i = 0; i < entries.size(); ++i) {
            if (!flow.quick || ((scope() & test_bit(entries[i].test)) && calib_registry::applicable(entries[i], ctx))) {
                tile_entry[n++] = uint8_t(i);
            }
        }
        return n;
    }

    /// Tests par bobine à refaire sur toutes les bobines : cochés à la main alors que tout était fait (CALIB-11), ou
    /// version augmentée ; les autres ne mesurent que les bobines sans valeur
    uint32_t redo_tests() {
        const auto records = assistant::records();
        return calib_registry::hand_redo(flow.mask & ~flow.offered, assistant::context()) | calib_registry::redo_mask(records);
    }

    /// Nom court : la pastille de l'en-tête (13 caractères)
    const char *name_of(Test test) {
        switch (test) {
        case Test::input_shaper:
            return N_("Input Shaper");
        case Test::phase_stepping:
            return N_("Phase step");
        case Test::speed_map:
            return N_("Speeds");
        case Test::damping:
            return N_("Damping");
        case Test::mpc:
            return "MPC";
        case Test::pa:
            return "PA";
        case Test::min_temp:
            return N_("Min temp");
        case Test::skew:
            return N_("XY skew");
        case Test::mmu_ptfe:
            return N_("Front PTFE");
        case Test::fan_response:
            return N_("Fans");
        case Test::nozzle_expansion:
            return N_("Expansion");
        case Test::e_jump:
            return N_("Fil. accel.");
        case Test::mmu_speed:
            return N_("MMU speed");
        case Test::accel_limit:
            return N_("Max accel.");
        case Test::accel_mount:
            return N_("Accel. mount");
        case Test::shaper_check:
            return N_("Shaper check");
        case Test::belts_retired:
        case Test::max_flow_retired:
        case Test::count:
            break;
        }
        return "";
    }

    /// Le nom en clair d'une tuile (les mêmes mots que le menu), et dessous le terme de Prusa ou à quoi il sert :
    /// chacun tient dans assistant_text(), dans toutes les langues (le banc d'images le vérifie)
    struct Naming {
        const char *title;
        const char *sub;
    };
    Naming naming(Test test) {
        switch (test) {
        case Test::accel_mount:
            return { N_("Accelerometer"), N_("Flat and firm") };
        case Test::phase_stepping:
            return { N_("Motor vibration"), "Phase stepping" };
        case Test::input_shaper:
            return { N_("Ringing on prints"), "Input shaper" };
        case Test::damping:
            return { N_("Axis damping"), N_("How fast it stops") };
        case Test::speed_map:
            return { N_("Critical speeds"), N_("Those that vibrate") };
        case Test::accel_limit:
            return { N_("Max acceleration"), N_("Useful in X and Y") };
        case Test::shaper_check:
            return { N_("Filter check"), N_("After input shaper") };
        case Test::mpc:
            return { N_("Nozzle heating"), N_("MPC model") };
        case Test::mmu_ptfe:
            return { N_("MMU tube length"), N_("Front PTFE") };
        case Test::nozzle_expansion:
            return { N_("Nozzle expansion"), N_("Exact height when hot") };
        case Test::pa:
            return { N_("PA, per spool"), N_("Sharp corners") };
        case Test::min_temp:
            return { N_("Min temperature"), N_("Per spool") };
        case Test::skew:
            return { N_("Squareness"), N_("To do by hand") };
        case Test::fan_response:
            return { N_("Fans"), N_("Start and vibration") };
        case Test::e_jump:
            return { N_("Filament acceleration"), N_("To do by hand") };
        case Test::mmu_speed:
            return { N_("MMU speed"), N_("To do by hand") };
        case Test::belts_retired:
        case Test::max_flow_retired:
        case Test::count:
            break;
        }
        return { "", "" };
    }

    int16_t nozzle() {
        return int16_t(std::lround(marlin_vars().active_hotend().temp_nozzle.get()));
    }

    bool cold() {
        auto &hotend = marlin_vars().active_hotend();
        return calib_registry::nozzle_cold(hotend.temp_nozzle.get(), hotend.target_nozzle.get());
    }

    bool run_finished() {
        const assistant::Progress p = assistant::progress();
        return !p.running && p.runs != flow.runs_at_start;
    }

    /// La buse a une chaussette en silicone (réglage de Prusa « Chaussette en silicone » de la tête)
    bool has_sock() {
#if HAS_HOTEND_TYPE_SUPPORT()
        return config_store().hotend_type.get(0) == HotendType::stock_with_sock;
#else
        return false;
#endif
    }

    /// L'assistant de Prusa en cours (input shaper ou phase stepping, lancé par la série), s'il est en haut
    struct PrusaWizard {
        ClientFSM fsm;
        PhaseUnderlyingType phase;
        fsm::PhaseData data;
    };
    std::optional<PrusaWizard> prusa_wizard() {
        const auto top = marlin_vars().peek_fsm_states([](const auto &states) { return states.get_top(); });
        if (!top || (top->fsm_type != ClientFSM::InputShaperCalibration && top->fsm_type != ClientFSM::PhaseSteppingCalibration)) {
            return std::nullopt;
        }
        return PrusaWizard { top->fsm_type, top->data.GetPhase(), top->data.GetData() };
    }

    /// Ce qu'il fait, en direct (fréquence, axe, calcul) ; vide sinon
    void prusa_live(char *out, size_t size) {
        out[0] = '\0';
        const auto w = prusa_wizard();
        if (!w) {
            return;
        }
        char format[32];
        if (w->fsm == ClientFSM::InputShaperCalibration) {
            switch (GetEnumFromPhaseIndex<PhasesInputShaperCalibration>(w->phase)) {
            case PhasesInputShaperCalibration::measuring_x_axis:
            case PhasesInputShaperCalibration::measuring_y_axis: {
                const bool x = GetEnumFromPhaseIndex<PhasesInputShaperCalibration>(w->phase) == PhasesInputShaperCalibration::measuring_x_axis;
                if (w->data[3]) {
                    _("calibrating %d%%").copyToRAM(format, sizeof(format));
                    snprintf(out, size, format, int(w->data[2] * 100 / 255));
                } else {
                    _("%c axis, %d Hz").copyToRAM(format, sizeof(format));
                    snprintf(out, size, format, x ? 'X' : 'Y', int(w->data[2]));
                }
                break;
            }
            case PhasesInputShaperCalibration::computing:
                _("computing %d%%").copyToRAM(format, sizeof(format));
                snprintf(out, size, format, int(w->data[0] * 100 / 255));
                break;
            default:
                break;
            }
        } else {
            const auto phase = GetEnumFromPhaseIndex<PhasesPhaseStepping>(w->phase);
            if (phase == PhasesPhaseStepping::calib_x || phase == PhasesPhaseStepping::calib_y) {
                _("%c axis").copyToRAM(format, sizeof(format));
                snprintf(out, size, format, phase == PhasesPhaseStepping::calib_x ? 'X' : 'Y');
            }
        }
    }

    /// « Annuler » de la série pendant un assistant de Prusa : son « Abandonner », dans les phases qui l'acceptent
    void abort_prusa_wizard() {
        const auto w = prusa_wizard();
        if (!w) {
            return;
        }
        bool abortable = false;
        if (w->fsm == ClientFSM::InputShaperCalibration) {
            switch (GetEnumFromPhaseIndex<PhasesInputShaperCalibration>(w->phase)) {
#if HAS_ATTACHABLE_ACCELEROMETER() // Prusa n'attend la buse froide que pour un accéléromètre à fixer
            case PhasesInputShaperCalibration::wait_for_extruder_temperature:
#endif
            case PhasesInputShaperCalibration::measuring_x_axis:
            case PhasesInputShaperCalibration::measuring_y_axis:
            case PhasesInputShaperCalibration::computing:
                abortable = true;
                break;
            default:
                break;
            }
        } else {
            switch (GetEnumFromPhaseIndex<PhasesPhaseStepping>(w->phase)) {
#if HAS_ATTACHABLE_ACCELEROMETER()
            case PhasesPhaseStepping::wait_for_extruder_temperature:
#endif
            case PhasesPhaseStepping::calib_x:
            case PhasesPhaseStepping::calib_y:
                abortable = true;
                break;
            default:
                break;
            }
        }
        if (abortable) {
            marlin_client::FSM_response(FSMAndPhase(w->fsm, w->phase), Response::Abort);
        }
    }

    /// L'écran d'une mesure de la série, avec ses courbes en direct ; vide : pas d'écran à nous (l'assistant la montre)
    ScreenFactory::Creator step_screen(const calib_registry::Step &s) {
        switch (s.test) {
        case Test::speed_map:
            return ScreenFactory::Screen<ScreenSpeedMap>;
        case Test::damping:
            return ScreenFactory::Screen<ScreenDamping>;
        case Test::input_shaper:
            return ScreenFactory::Screen<ScreenShaper>;
#if HAS_LOADCELL() && HAS_MMU2()
        case Test::nozzle_expansion:
            return ScreenFactory::Screen<ScreenNozzleExpansion>;
        case Test::mpc:
            return mpc_calibration_screen();
        case Test::pa:
            return ScreenFactory::ScreenWithArg<ScreenPa>(s.slot);
        case Test::min_temp:
            return ScreenFactory::ScreenWithArg<ScreenSpoolCalib>(s.slot);
        case Test::e_jump:
            return ScreenFactory::ScreenWithArg<ScreenEJump>(s.slot);
        case Test::mmu_speed:
            return ScreenFactory::Screen<ScreenMmuSpeed>;
#endif
#if !HAS_INDX() // INDX : son écran mesure le temps de montée (refusé, IC-7) ; l'assistant montre les vibrations
        case Test::fan_response:
            return ScreenFactory::Screen<ScreenFanResponse>;
#endif
        default:
            return {};
        }
    }

    // UI-35 : chaque G-code de l'assistant part sans attendre (try_gcode) ; file pleine, l'étape ne change pas et le clic
    // (ou le tour suivant, pour ce que update() enchaîne) le relance

    void enter_cooling() {
        if (accelerometer_off_nozzle() && try_gcode("M1989 H")) { // chauffe coupée, ventilateur, origine (sans l'accéléromètre), buse au centre
            flow.stage = Stage::cooling;
        }
    }

    /// « Continuer » une fois l'accéléromètre fixé : M1989 A le vérifie
    void start_check() {
        const uint16_t checks = assistant::check_count();
        if (try_gcode("M1989 A")) {
            accelerometer_asked(); // il y est, même si une question d'un autre écran l'avait dit retiré entre-temps
            if (std::exchange(flow.mount_failed, false)) { // « Réessayer » : la pose et les tests qu'elle a fait passer repartent
                flow.started &= ~calib_registry::retry_mask(Test::accel_mount, flow.started, assistant::result);
            }
            flow.checks_at_request = checks;
            flow.stage = Stage::checking;
        }
    }

    /// Accéléromètre à fixer le temps des tests (CORE One) : chaussette, pose, retrait. Celui de la CORE One L est dans
    /// la tête : ni question, ni étape de pose ou de retrait
    constexpr bool attachable = HAS_ATTACHABLE_ACCELEROMETER();

    /// Lance les tests restants de la série à froid, accéléromètre fixé (accel : la réponse du ventilateur y passe aussi,
    /// avant « Retirez l'accéléromètre »), ou tous les autres
    void run_part(bool accel) {
        if (marlin_client::is_printing()) {
            // CALIB-4 : M1989 R serait refusé. L'étape reste (reprise après l'impression) ; la suite automatique d'une série
            // attend, elle, un appui : jamais un départ tout seul à la fin de l'impression
            if (flow.stage == Stage::accel_run) {
                flow.stage = attachable ? Stage::detach : Stage::bed;
            } else {
                MsgBoxWarning(_("Not while printing."), Responses_Ok);
            }
            return;
        }
        const uint32_t part = flow.mask & (accel ? cold_tests() : ~accel_tests()) & ~flow.started;
        const uint16_t runs = assistant::progress().runs;
        char gcode[40];
        snprintf(gcode, sizeof(gcode), "M1989 R%lu S%lu", static_cast<unsigned long>(part), static_cast<unsigned long>(part & redo_tests()));
        if (!try_gcode(gcode)) {
            return;
        }
        flow.started |= part;
        flow.runs_at_start = runs;
        flow.stage = accel ? Stage::accel_run : Stage::cell_run;
    }

    /// La buse est froide et la tête à sa place : l'accéléromètre à fixer (une consigne, rien ne bouge), ou celui de la CORE One L à
    /// vérifier
    void after_cooling() {
        (void)try_gcode("M107"); // ventilateur de M1989 H
        if (!attachable) {
            start_check();
        } else {
            accelerometer_asked(); // UI-42 : son retrait sera confirmé avant toute chauffe
            flow.stage = has_sock() ? Stage::sock_off : Stage::attach;
        }
    }

    void next_after_accel(bool bed_checked = false);

    /// Fin d'une série à l'accéléromètre : les autres tests à l'accéléromètre, puis « Retirez l'accéléromètre »
    /// (l'accélération max utile n'est qu'une information : V-01)
    void after_accel_part() {
        if (!flow.cancelled && (flow.mask & cold_tests() & ~flow.started)) {
            run_part(true);
        } else if (attachable && !flow.cancelled && (flow.mask & test_bit(Test::accel_mount)) && assistant::result(Test::accel_mount) == Result::failed
            && !marlin_client::is_printing()) {
            flow.mount_failed = true; // dit tout de suite, l'accéléromètre encore sur la buse, pas après la série qui chauffe (n° 33)
            flow.stage = Stage::attach;
        } else if (attachable) {
            flow.stage = Stage::detach; // aussi après « Annuler » : l'accéléromètre est encore sur la buse
        } else {
            next_after_accel();
        }
    }

    /// Tests qui restent après l'accéléromètre
    uint32_t rest_after_accel() {
        return flow.mask & ~accel_tests() & ~flow.started;
    }

    /// Après l'accéléromètre (fait, passé, annulé ou absent) : son retrait s'il a pu être fixé (UI-42 : rien ne chauffe
    /// ni n'extrude avant), plateau, puis le reste ; sinon le bilan. bed_checked : le plateau vide a déjà été confirmé avec
    /// le retrait de l'accéléromètre (une question de moins, demande du 08/12)
    void next_after_accel(bool bed_checked) {
        using assistant_flow::Next;
        const uint32_t rest = rest_after_accel();
        switch (assistant_flow::after_accel(attachable ? accel::mounted.load() : assistant_flow::Accel::removed, assistant::accelerometer() == Accelerometer::yes,
            flow.cancelled, rest != 0, (rest & bed_tests()) != 0, bed_checked)) {
        case Next::detach:
            flow.stage = Stage::detach;
            break;
        case Next::summary:
            flow.stage = Stage::summary;
            break;
        case Next::bed:
            flow.stage = Stage::bed;
            break;
        case Next::run:
            run_part(false);
            break;
        }
    }

    /// session : tests montrés au bilan (cochés d'office et décochés compris, ou ceux du bilan pour « Réessayer ») ; mask : ceux à
    /// lancer
    void start_session(uint32_t session, uint32_t mask, bool ask) {
        if (marlin_client::is_printing()) {
            MsgBoxWarning(_("Not while printing."), Responses_Ok);
            return;
        }
        if (marlin_vars().is_processing.get()) {
            // ECR-1 : la série attendrait derrière un G-code long (musique, MPC, chargement) sans pouvoir s'annuler avant
            MsgBoxWarning(_("Printer is busy. Please try repeating the action later."), Responses_Ok);
            return;
        }
#if HAS_INDX()
        // Une tête prise pour toute la série : docks et décalages des outils réussis d'abord (serpent de Prusa) ; rien ne bouge
        if (SelftestSnake::get_test_result(SelftestSnake::Action::DockCalibration, AllTools {}) != TestResult::passed
            || SelftestSnake::get_test_result(SelftestSnake::Action::ToolOffsetsCalibration, AllTools {}) != TestResult::passed) {
            MsgBoxWarning(_("Calibrate the docks and the tool offsets first: Control > Calibrations & Tests."), Responses_Ok);
            return;
        }
#endif
        const Flow before = flow;
        flow.session = session | mask;
        flow.mask = mask;
        flow.skip_index = 0xff;
        flow.started &= ~mask; // « Réessayer » : les autres tests gardent leur résultat au bilan (audit du 22/12, n° 32)
        flow.cancelled = flow.check_failed = flow.mount_failed = false;
        // « Ventilateurs » seul mesure aussi leurs vibrations, buse froide : comme les autres, si l'accéléromètre est là (audit du 22/12, n° 34)
        const bool fan_vibrations = (mask & test_bit(Test::fan_response)) && assistant::accelerometer() == Accelerometer::yes;
        if (!(mask & accel_tests()) && !fan_vibrations) {
            next_after_accel();
        } else if (attachable && (ask || assistant::accelerometer() != Accelerometer::yes)) {
            flow.stage = Stage::ask_accel;
        } else {
            enter_cooling();
        }
        if (flow.stage == before.stage) {
            flow = before; // rien n'est parti (file pleine, accéléromètre pas retiré) : la proposition ou le bilan reste tel quel
        } else {
            flow.summary_seen = false; // un nouveau bilan viendra
        }
    }

    void cancel() {
        if ((flow.stage == Stage::accel_run || flow.stage == Stage::cell_run || flow.stage == Stage::bed_full)
            && !confirm(_("Stop the calibration series? The current measurement stops and the next ones are not done."), style::Tone::danger,
                ui::tr(N_("Stop everything")), ui::tr(N_("Keep measuring")))) {
            return;
        }
        flow.cancelled = true;
        switch (flow.stage) {
        case Stage::accel_run:
        case Stage::cell_run:
            assistant::request_cancel(); // la série finit l'étape en cours sans lancer la suivante
            abort_prusa_wizard();
            break;
        case Stage::bed_full:
            assistant::request_cancel();
            if (try_gcode("M1989 C")) { // la série en pause passe les étapes restantes et finit
                flow.stage = Stage::cell_run;
            }
            break;
        case Stage::cooling:
        case Stage::sock_off:
            (void)try_gcode("M107"); // ventilateur de M1989 H ; file pleine, il tourne jusqu'à la prochaine consigne
            next_after_accel(); // chaussette retirée, ou accéléromètre fixé avant une origine perdue : le retrait d'abord
            break;
        case Stage::attach:
        case Stage::checking:
        case Stage::rehome:
            // Chaussette retirée, accéléromètre peut-être fixé : les remettre en ordre avant toute chauffe
            (void)try_gcode("M107");
            flow.stage = attachable ? Stage::detach : Stage::summary;
            break;
        default:
            next_after_accel(); // UI-43 : sous la question, la série a pu arriver au retrait ; il reste à faire avant le bilan
            break;
        }
    }

    /// Ce que montre une tuile : le repère de son état, et ce qu'elle a sous son nom
    struct TileView {
        Mark mark = Mark::none; ///< none : test sans objet ici
        const char *sub = nullptr; ///< où il en est ; nullptr : le terme ou l'usage du test (naming())
        bool active = false; ///< touchable : cocher, voir ou refaire un test du bilan, ouvrir l'écran d'un test manuel
        bool checked = false; ///< proposition : coché (aspect selected, DESIGN-1)
    };

    TileView tile_view(const Entry &e, const calib_registry::Context &ctx, const calib_registry::Record &record, const assistant::Progress &p) {
        const uint32_t b = test_bit(e.test);
        const bool open_stage = flow.stage == Stage::propose || flow.stage == Stage::summary;
        if (!calib_registry::applicable(e, ctx)) {
            return { Mark::none, N_("Not needed here") };
        }
        // Par bobine : fait seulement si chacune a sa mesure, pas dès la première fois
        const bool done = (e.needs & calib_registry::filament) ? !calib_registry::spools_to_measure(e.test, ctx, false) : !calib_registry::outdated(e, record);
        if (!e.automatic) {
            return { Mark::manual, done ? static_cast<const char *>(N_("Already done")) : nullptr, open_stage };
        }
        if (flow.stage == Stage::propose) {
            return { done ? Mark::done : Mark::todo, nullptr, true, (flow.mask & b) != 0 }; // le toucher coche ou décoche
        }
        if (!(flow.session & b)) { // pas dans cette session
            return done ? TileView { Mark::done, N_("Already done") } : TileView { Mark::skipped, N_("Later") };
        }
        const bool summary = flow.stage == Stage::summary;
        if (flow.started & b) {
            switch (assistant::result(e.test)) {
            case Result::ok: // bilan : ses chiffres
                return { Mark::done, N_("Passed"), summary };
            case Result::failed:
                return { Mark::failed, summary ? N_("Failed: see why") : N_("Failed"), summary };
            case Result::skipped:
                return { Mark::skipped, N_("Skipped"), summary };
            case Result::none:
                if (p.running && p.step.test == e.test) {
                    return { Mark::running, N_("In progress"), step_screen(p.step).func != nullptr }; // ses courbes
                }
                break;
            }
        }
        // À venir ; sinon passé : décoché, ou laissé par la série d'avant (« Réessayer » un autre test, n° 32)
        return !summary && (flow.mask & b) ? TileView { Mark::todo, N_("Coming next") } : TileView { Mark::skipped, N_("Skipped"), summary };
    }

    // ---- Chiffres du bilan (seulement mesurés ou calculés ; prédictions marquées « estimé ») ----

    constexpr int16_t none = calib_registry::no_value;

    /// Texte écrit dans un tampon, coupé s'il est trop long
    class Writer {
    public:
        explicit Writer(std::span<char> out)
            : out(out) {
            out[0] = '\0';
        }

        [[gnu::format(printf, 2, 3)]] void add(const char *format, ...) {
            if (n + 1 >= out.size()) {
                return;
            }
            va_list args;
            va_start(args, format);
            const int w = vsnprintf(out.data() + n, out.size() - n, format, args);
            va_end(args);
            n = w > 0 ? std::min(out.size() - 1, n + size_t(w)) : n;
        }

        /// Texte traduit tel quel, copié directement dans la place qui reste (un tampon de 96 coupait les phrases
        /// françaises longues : « … comme le montre Pru », photo du 24/11)
        void text(const char *msgid) {
            if (n + 1 < out.size()) {
                n += _(msgid).copyToRAM(out.data() + n, out.size() - n);
            }
        }

        /// Texte déjà traduit (et mis en forme), copié dans la place qui reste
        void view(string_view_utf8 s) {
            if (n + 1 < out.size()) {
                n += s.copyToRAM(out.data() + n, out.size() - n);
            }
        }

        /// Libellé traduit en tête de ligne
        void label(const char *msgid) {
            if (n && out[n - 1] != '\n') {
                add("\n");
            }
            text(msgid);
            add(" ");
        }

        /// v / div avec ses décimales et son unité ; « -- » sans valeur
        void scaled(int16_t v, int div, const char *unit = "") {
            if (v == none) {
                add("--");
            } else if (div == 1) {
                add("%d%s", int(v), unit);
            } else {
                add(div == 10 ? "%.1f%s" : (div == 1000 ? "%.3f%s" : "%.4f%s"), double(v) / div, unit);
            }
        }

        /// « X -62 % » d'une baisse en % ; « X -- » sans valeur
        void drop(char axis, int16_t v) {
            add("%c ", axis);
            if (v == none) {
                add("--");
            } else {
                add("%+d %%", -int(v));
            }
        }

    private:
        std::span<char> out;
        size_t n = 0;
    };

    bool any(const calib_registry::Numbers &n, size_t from, size_t to) {
        return std::any_of(n.begin() + from, n.begin() + to, [](int16_t v) { return v != none; });
    }

    /// Vibrations des ventilateurs (M2001 V) : par ventilateur, amplitude à sa fréquence de rotation et comparaison à
    /// sa référence (une valeur seule ne dit rien)
    void fan_vibration_details(Writer &w) {
        static constexpr const char *names[fan_vibration::fan_count] = { N_("part"), N_("hotend"), N_("chamber 1"), N_("chamber 2") };
        w.label(N_("Fan vibration at its speed:"));
        if (fan_vibration::status() != fan_vibration::Status::done) {
            w.text(fan_vibration::status() == fan_vibration::Status::no_accelerometer ? N_("not measured, no accelerometer") : N_("not measured"));
            return;
        }
        for (uint8_t i = 0; i < fan_vibration::fan_count; ++i) {
            const fan_vibration::FanResult &f = fan_vibration::last().fans[i];
            if (!f.present) {
                continue;
            }
            w.add("\n ");
            w.text(names[i]);
            w.text(N_(": "));
            switch (f.verdict) {
            case vibration::Verdict::not_detected:
                w.text(N_("not picked up from the nozzle"));
                break;
            case vibration::Verdict::reference:
                w.add("%.3f m/s2, ", double(f.level.value));
                w.text(N_("now its reference"));
                break;
            case vibration::Verdict::ok:
            case vibration::Verdict::worse:
                w.add("%.3f m/s2, x%.1f ", double(f.level.value), double(f.level.value / *f.reference));
                w.text(f.verdict == vibration::Verdict::worse ? N_("vs reference: imbalance or wear?") : N_("vs reference"));
                break;
            }
        }
    }

    /// CAL-2 : la raison d'un refus ou d'un échec avant la fin d'une mesure à l'accéléromètre, la même phrase que son écran
    /// (S : damping::Status, speed_map::Status ou vibration::Status, mêmes noms) ; nullptr : rien de refusé
    template <class S>
    const char *accel_refusal_text(S st) {
        switch (st) {
        case S::printing:
            return N_("Not while printing.");
        case S::hot_nozzle:
            return N_("Let the nozzle cool below 50°C, then start again.");
        case S::no_accelerometer:
            return N_("Accelerometer not responding.");
        case S::failed:
            return N_("Measurement failed.");
        case S::no_dock:
            return N_("Please calibrate the docks first.");
        default:
            break;
        }
        if constexpr (requires { S::no_room; }) {
            if (st == S::no_room) {
                return N_("No room on this axis");
            }
        }
        return nullptr;
    }

    /// Le texte ci-dessus pour un test à l'accéléromètre en échec ; false sans raison connue
    bool accel_refusal(Test test, Writer &w) {
        const char *text = nullptr;
        switch (test) {
        case Test::damping:
            text = accel_refusal_text(damping::status());
            break;
        case Test::speed_map:
            text = accel_refusal_text(speed_map::status());
            break;
        case Test::accel_limit:
            text = accel_refusal_text(accel_limit::status());
            break;
        case Test::accel_mount:
            text = accel_refusal_text(accel_mount::status());
            break;
        case Test::shaper_check:
            text = accel_refusal_text(shaper_check::status());
            break;
        default:
            break;
        }
        if (!text) {
            return false;
        }
        w.text(text);
        return true;
    }

    /// Pose de l'accéléromètre (M2005) jugée mauvaise : la raison et ce qu'il faut faire ; false sans mesure finie
    bool mount_reason(Writer &w) {
        const accel_mount::Measurement &m = accel_mount::last();
        if (accel_mount::status() != vibration::Status::done || m.verdict == vibration::Mount::ok) {
            return false;
        }
        char format[112];
        switch (m.verdict) {
        case vibration::Mount::tilted:
            _("The accelerometer is clipped askew (tilt %d deg). Clip it flat on the nozzle.").copyToRAM(format, sizeof(format));
            w.add(format, std::isfinite(m.tilt_deg) ? int(std::lround(m.tilt_deg)) : 90);
            break;
        case vibration::Mount::loose:
            w.text(N_("The accelerometer moves on the nozzle: it barely follows the moves. Clip it firmly."));
            break;
        case vibration::Mount::ok:
            break;
        }
        return true;
    }

    /// Vérification de l'input shaper (M2006) en échec : l'axe dont le filtre ne retire presque plus rien
    bool shaper_reason(Writer &w) {
        const shaper_check::Measurement &m = shaper_check::last();
        if (shaper_check::status() != vibration::Status::done) {
            return false;
        }
        bool any_filter = false, written = false;
        char format[112];
        for (uint8_t i = 0; i < shaper_check::axis_count; ++i) {
            any_filter = any_filter || m.has_filter[i];
            if (m.verdict[i] == vibration::ShaperCheck::weak) {
                _("Axis %c: the filter removes only %d%% of the ringing. Redo the input shaper.").copyToRAM(format, sizeof(format));
                if (written) {
                    w.add("\n");
                }
                w.add(format, 'X' + i, int(std::lround(100.f * m.reduction[i])));
                written = true;
            }
        }
        if (!any_filter) {
            w.text(N_("No input shaper filter set: do the input shaper first."));
            written = true;
        }
        return written;
    }

    /// Ventilateurs (M2001 V) en échec (retour du 24/11 : « le test n'est pas allé au bout », sans dire pourquoi) : la
    /// partie qui a échoué et sa raison ; false sans raison connue
    bool fan_reason(Writer &w) {
        bool written = false;
        const auto line = [&](const char *msgid) {
            if (written) {
                w.add("\n");
            }
            w.text(msgid);
            written = true;
        };
        switch (fan_response::status()) {
        case fan_response::Status::no_signal: {
            char format[160];
            _("Print fan: no speed read at 100%% (%d RPM). Check that it spins and its cable.").copyToRAM(format, sizeof(format));
            w.add(format, int(std::lround(fan_response::result().rise.rpm)));
            written = true;
            break;
        }
        case fan_response::Status::stopped:
            line(N_("Print fan rise time: stopped before the end."));
            break;
        case fan_response::Status::hot_nozzle:
            line(N_("Let the nozzle cool below 50°C, then start again."));
            break;
        default:
            break;
        }
        switch (fan_vibration::status()) {
        case vibration::Status::failed:
            line(N_("Fan vibration: the accelerometer stopped answering or lost samples. Check its cable, then redo Fans."));
            break;
        case vibration::Status::stopped:
            line(N_("Fan vibration: stopped before the end."));
            break;
        default:
            break;
        }
        return written;
    }

#if HAS_LOADCELL() && HAS_MMU2()
    /// CALIB-3 : PA, température minimale, MPC en échec : la raison qu'en donne leur écran (« le test n'est pas allé au
    /// bout » cachait un K trouvé mais peu sûr, à choisir à l'œil) ; par bobine, celle de la dernière mesure, précédée de
    /// son emplacement. before : écrit avant, s'il y a une raison. false sans raison connue
    bool measure_reason(Test test, Writer &w, const char *before = "") {
        StringViewUtf8Parameters<24> params;
        style::Tone tone = style::Tone::neutral; // le bilan ne montre que la phrase
        switch (test) {
        case Test::pa:
            if (const pa::Status st = pa::status(); st.phase == pa::Phase::failed) {
                w.add("%s%d: ", before, st.slot + 1);
                w.view(pa_error_text(st, params, tone));
                return true;
            }
            break;
        case Test::min_temp:
            if (const calib::Status st = calib::status(); st.phase == calib::Phase::failed) {
                w.add("%s%d: ", before, st.slot + 1);
                w.view(spool_calib_error_text(st.error));
                return true;
            }
            break;
        case Test::mpc:
            if (const mpc::TuneStatus st = mpc::tune_status(); st.phase == mpc::Phase::failed) {
                w.add("%s", before);
                w.view(mpc_error_text(st.error));
                return true;
            }
            break;
        default:
            break;
        }
        return false;
    }
#endif

    /// Les tests que la prochaine proposition cochera d'office (pas encore faits dans cette version, ou une bobine sans valeur)
    uint32_t still_to_do() {
        return calib_registry::proposed(assistant::context(), assistant::records());
    }

    /// Détail d'un test du bilan : ses chiffres, d'avant et d'après
    void build_details(Test test, Writer &w) {
        const calib_registry::Numbers &a = assistant::numbers_after(test);
        const calib_registry::Numbers &b = assistant::numbers_before(test);
        // Test par bobine : les chiffres des bobines réussies, même si une autre a échoué ou a été passée ; « -- » pour celle-là
        const bool shown = calib_registry::numbers_shown(calib_registry::entry(test), assistant::result(test), a);
        if (!(flow.started & test_bit(test)) || (assistant::result(test) == Result::skipped && !shown)) {
            // CALIB-13 : « reste à faire » seulement s'il sera reproposé ; un test déjà réussi passé garde sa calibration
            w.text(still_to_do() & test_bit(test) ? N_("Skipped: still to do next time.") : N_("Skipped: the previous calibration still applies."));
            return;
        }
        if (assistant::result(test) == Result::failed
            && ((test == Test::accel_mount && mount_reason(w)) || (test == Test::shaper_check && shaper_reason(w)) || (test == Test::fan_response && fan_reason(w)))) {
            return;
        }
        if (assistant::result(test) == Result::failed && accel_refusal(test, w)) { // CAL-2
            return;
        }
#if HAS_LOADCELL() && HAS_MMU2()
        if (assistant::result(test) == Result::failed && !shown && measure_reason(test, w)) {
            return;
        }
#endif
        if (!shown) {
            w.text(N_("No numbers: the test did not finish."));
            return;
        }
        const auto pair = [&](const calib_registry::Numbers &n, const char *names, int div, const char *unit) {
            for (uint8_t i = 0; i < 2; ++i) {
                w.add(i ? ", %c " : "%c ", names[i]);
                w.scaled(n[i], div, unit);
            }
        };
        switch (test) {
        case Test::input_shaper: {
            const auto filters = [&](const calib_registry::Numbers &n) {
                for (uint8_t i = 0; i < 2; ++i) {
                    w.add(i ? ", %c " : "%c ", i ? 'Y' : 'X');
                    if (n[2 * i + 1] == none) {
                        w.add("--");
                    } else {
                        w.add("%s ", input_shaper::to_string(input_shaper::Type(n[2 * i])));
                        w.scaled(n[2 * i + 1], 10, " Hz");
                    }
                }
            };
            w.label(N_("Filters:"));
            filters(a);
            if (any(b, 0, 4)) {
                w.label(N_("Before:"));
                filters(b);
            }
            w.label(N_("Vibrations vs no filter (estimated):"));
            w.drop('X', a[4]);
            w.add(", ");
            w.drop('Y', a[5]);
            if (any(a, 6, 8)) {
                w.label(N_("Vibrations vs before (estimated):"));
                w.drop('X', a[6]);
                w.add(", ");
                w.drop('Y', a[7]);
            }
            break;
        }
        case Test::phase_stepping:
            w.label(N_("Motor vibrations (measured by Prusa):"));
            w.drop('X', a[0]);
            w.add(", ");
            w.drop('Y', a[1]);
            if (any(b, 0, 2)) {
                w.label(N_("Before:"));
                w.drop('X', b[0]);
                w.add(", ");
                w.drop('Y', b[1]);
            }
            break;
        case Test::damping:
            w.label(N_("Damping:"));
            pair(a, "XY", 1000, "");
            w.label(N_("Cycles to damp ringing to 5% (estimated):"));
            for (uint8_t i = 0; i < 2; ++i) {
                w.add(i ? ", %c " : "%c ", "XY"[i]);
                if (a[i] == none) {
                    w.add("--");
                } else {
                    w.add("%.1f", double(calib_registry::ringing_cycles(a[i] / 1000.f)));
                }
            }
            w.add(" (0.1: %.1f)", double(calib_registry::ringing_cycles(0.1f)));
            if (any(b, 0, 2)) {
                w.label(N_("Before:"));
                pair(b, "XY", 1000, "");
            }
            break;
        case Test::speed_map:
            w.label(N_("Critical speeds:"));
            w.add("%d (X %d, Y %d), %d-%d mm/s", int(a[0]), int(a[1]), int(a[2]), int(speed_map::speed_start),
                int(a[0] ? speed_map::speed_end : speed_map::reliable_speed())); // « aucune » ne vaut que jusque-là
            if (b[0] != none) {
                w.label(N_("Before:"));
                w.add("%d", int(b[0]));
            }
            break;
#if HAS_LOADCELL() && HAS_MMU2()
        case Test::mpc: {
            const auto model = [&](const calib_registry::Numbers &n) {
                w.add("P ");
                w.scaled(n[0], 10, " W, C ");
                w.scaled(n[1], 10, " J/K, A ");
                w.scaled(n[2], 1000, " W/K, F ");
                w.scaled(n[3], 1000, " W/K");
            };
            w.label(N_("MPC model:"));
            model(a);
            if (any(b, 0, 4)) {
                w.label(N_("Before:"));
                model(b);
            }
            break;
        }
        case Test::mmu_ptfe:
            w.label(N_("Front PTFE length:"));
            w.scaled(a[0], 1, " mm");
            w.label(N_("Measured:"));
            w.scaled(a[1], 1, " mm");
            if (b[0] != none) {
                w.label(N_("Before:"));
                w.scaled(b[0], 1, " mm");
            }
            break;
#endif
        case Test::fan_response: {
#if !HAS_INDX() // INDX : ni temps de montée ni avance (M2001, IC-7), les vibrations seules
            const auto lead = [&](int16_t ds) {
                if (ds == 0) {
                    w.text(N_("Off"));
                } else {
                    w.scaled(ds, 10, " s");
                }
            };
            w.label(N_("Print fan rise time:"));
            w.scaled(a[0], 1000, " s");
            w.add(" (");
            StringViewUtf8Parameters<8> params;
            w.view(_("%d RPM").formatted(params, int(std::lround(fan_response::result().rise.rpm))));
            w.add(")");
            w.label(N_("Fan lead applied:"));
            lead(a[1]);
            if (b[1] != none) {
                w.label(N_("Before:"));
                lead(b[1]);
                if (b[0] != none) {
                    w.add(", ");
                    w.scaled(b[0], 1000, " s");
                }
            }
#endif
            fan_vibration_details(w);
            break;
        }
        case Test::accel_limit: {
            w.label(N_("Max useful accel., mm/s\xC2\xB2:"));
            for (uint8_t i = 0; i < 2; ++i) {
                w.add(i ? ", %c " : "%c ", "XY"[i]);
                w.scaled(a[i], 1);
                if (a[i] != none && a[i] == int16_t(accel_limit::last().top[i])) {
                    w.add("+");
                }
            }
            w.label(N_("M201 before:"));
            pair(b, "XY", 1, "");
            w.add("\n");
            w.text(N_("+: no rise up to the top level. --: in the noise, nothing to change."));
            break;
        }
        case Test::accel_mount:
            w.label(N_("Tilt:"));
            w.scaled(a[0], 10, "\xC2\xB0");
            w.label(N_("Share of the moved axis:"));
            for (uint8_t i = 0; i < 2; ++i) {
                w.add(i ? ", %c " : "%c ", "XY"[i]);
                w.scaled(a[1 + i], 1, " %");
            }
            w.label(N_("Noise at rest:"));
            w.scaled(a[3], 1000, " m/s\xC2\xB2");
            if (b[0] != none) {
                w.label(N_("Before:"));
                w.scaled(b[0], 10, "\xC2\xB0");
            }
            break;
        case Test::shaper_check:
            w.label(N_("Ringing removed by the filter:"));
            for (uint8_t i = 0; i < 2; ++i) {
                w.add(i ? ", %c " : "%c ", "XY"[i]);
                w.scaled(a[i], 1, " %");
            }
            if (a[2] != none) {
                w.add(" (%d mm/s\xC2\xB2)", int(a[2]));
            }
            if (any(b, 0, 2)) {
                w.label(N_("Before:"));
                for (uint8_t i = 0; i < 2; ++i) {
                    w.add(i ? ", %c " : "%c ", "XY"[i]);
                    w.scaled(b[i], 1, " %");
                }
            }
            w.add("\n");
            w.text(N_("--: no filter on this axis, or no ringing even without it."));
            break;
#if HAS_LOADCELL() && HAS_MMU2()
        case Test::nozzle_expansion: {
            constexpr const char *unit = " \xC2\xB5m/\xC2\xB0""C";
            w.label(N_("Measured slope:"));
            w.scaled(a[0], 1000, unit);
            w.label("Prusa:"); // le même mot partout : « Valeur Prusa » (audit du 22/12, n° 108)
            w.scaled(a[1], 1000, unit);
            w.label(N_("At 250\xC2\xB0""C vs Prusa:"));
            w.add("%+.1f \xC2\xB5m", a[2] == none ? 0.0 : a[2] / 10.0);
            w.label(N_("Hysteresis:"));
            w.scaled(a[3], 10, " \xC2\xB5m");
            w.label(N_("Before:"));
            if (b[0] == none) {
                w.text(N_("Prusa value"));
            } else {
                w.scaled(b[0], 1000, unit);
            }
            break;
        }
        case Test::mmu_speed:
            w.label(N_("Pulley speed:"));
            w.scaled(a[0], 1, " mm/s");
            if (b[0] != none) {
                w.add(" (");
                w.text(N_("before"));
                w.add(" %d)", int(b[0]));
            }
            w.label(N_("Load + unload cycle (measured):"));
            w.scaled(a[1], 10, " s");
            w.add(" -> ");
            w.scaled(a[2], 10, " s");
            w.label(N_("Last speed without error:"));
            w.scaled(a[3], 1, " mm/s");
            break;
        case Test::pa:
        case Test::min_temp:
            w.label(test == Test::pa ? N_("K per spool (before):") : N_("Min temperature per spool, \xC2\xB0""C (material):"));
            for (uint8_t slot = 0; slot < VirtualToolIndex::count; ++slot) {
                if (a[slot] == none && b[slot] == none && !(assistant::context().spools & (1u << slot))) {
                    continue;
                }
                w.add("\n %d: ", slot + 1);
                const int div = test == Test::pa ? 10000 : 1;
                if (test == Test::min_temp && a[slot] != none && (calib::record(slot).flags & calib::Record::temperature_floor)) {
                    StringViewUtf8Parameters<8> params;
                    w.view(_("%d° or less").formatted(params, int(a[slot]))); // CALIB-21 : le plancher atteint, comme la carte de son écran
                } else {
                    w.scaled(a[slot], div);
                }
                w.add(" (");
                if (test == Test::min_temp) {
                    w.add("%d", int(FilamentType::for_tool(VirtualToolIndex::from_raw(slot)).parameters().nozzle_temperature));
                } else {
                    w.scaled(b[slot], div);
                }
                w.add(")");
            }
            if (assistant::result(test) == Result::failed) {
                measure_reason(test, w, "\n"); // CALIB-3 : celle qui a échoué, et pourquoi
            }
            break;
        case Test::e_jump: {
            // F avant → après avec le K de chaque emplacement, puis la ligne 0,45 × 0,2 qu'elle permet (calculée)
            const auto line = [](int16_t f) {
                return f == none ? none : int16_t(std::lround(e_jump::line_accel(float(f))));
            };
            w.label(N_("Max filament accel. per spool, mm/s\xC2\xB2 (before):"));
            for (uint8_t slot = 0; slot < VirtualToolIndex::count; ++slot) {
                if (a[slot] != none || b[slot] != none) {
                    w.add("\n %d: ", slot + 1);
                    w.scaled(a[slot], 1);
                    w.add(" (");
                    w.scaled(b[slot], 1);
                    w.add(")");
                }
            }
            w.label(N_("Line 0.45 x 0.2 mm, mm/s\xC2\xB2 (estimated):"));
            for (uint8_t slot = 0; slot < VirtualToolIndex::count; ++slot) {
                if (a[slot] != none) {
                    w.add("\n %d: ", slot + 1);
                    w.scaled(line(a[slot]), 1);
                    w.add(" (");
                    w.scaled(line(b[slot]), 1);
                    w.add(")");
                }
            }
            break;
        }
#else
        default: // INDX : série « Chauffe » absente
            break;
#endif
        case Test::skew:
        case Test::belts_retired:
        case Test::max_flow_retired:
        case Test::count:
            break;
        }
    }

    /// « Refaire les échecs » : chacun comme son « Réessayer » (retry_mask) ; 0 : aucun échec dans cette session
    uint32_t failed_mask() {
        uint32_t mask = 0;
        for (const Entry &e : entries) {
            if ((flow.session & flow.started & test_bit(e.test)) && e.automatic && assistant::result(e.test) == Result::failed) {
                mask |= calib_registry::retry_mask(e.test, flow.started, assistant::result);
            }
        }
        return mask;
    }

    /// Bilan : réussites, échecs, puis les gains principaux en une ligne. brief : le compte, pour les lignes de l'écran ; le
    /// bilan complet s'ouvre par « Voir le bilan »
    void build_summary(Writer &w, bool brief = false) {
        int ok = 0, failed = 0, skipped = 0;
        for (const Entry &e : entries) {
            if (!(flow.session & test_bit(e.test)) || !e.automatic) {
                continue;
            }
            const Result r = (flow.started & test_bit(e.test)) ? assistant::result(e.test) : Result::skipped; // décoché
            ok += r == Result::ok;
            failed += r == Result::failed;
            skipped += r == Result::skipped || r == Result::none;
        }
        char format[96];
        if (brief) {
            w.text(N_("Finished."));
            bool ok_written = false;
            const auto count = [&](const char *msgid, int n) { // seulement ce qui est arrivé
                if (n) {
                    _(msgid).copyToRAM(format, sizeof(format));
                    w.add(std::exchange(ok_written, true) ? " \xC2\xB7 " : " ");
                    w.add(format, n);
                }
            };
            count(N_("Passed: %d"), ok);
            count(N_("Failed: %d"), failed);
            count(N_("Skipped: %d"), skipped);
            w.add("\n");
            w.text(N_("Touch a test to see its numbers."));
            return;
        }
        _("Finished: %d OK, %d failed, %d skipped. Touch a test for its numbers.").copyToRAM(format, sizeof(format));
        w.add(format, ok, failed, skipped);
        bool first = true;
        const auto next = [&](const char *msgid) {
            w.add(first ? "\n" : ", ");
            first = false;
            w.text(msgid);
        };
        const auto done = [&](Test t) {
            return (flow.started & test_bit(t)) && assistant::result(t) == Result::ok;
        };
        if (const auto &a = assistant::numbers_after(Test::input_shaper); done(Test::input_shaper) && a[4] != none && a[5] != none) {
            next(N_("Vibrations vs no filter"));
            w.add(" X %+d %%, Y %+d %% ", -int(a[4]), -int(a[5]));
            w.text(N_("(estimated)"));
        }
        if (const auto &a = assistant::numbers_after(Test::phase_stepping); done(Test::phase_stepping) && a[0] != none) {
            next(N_("motors"));
            w.add(" X -%d %%, Y -%d %%", int(a[0]), int(a[1] == none ? 0 : a[1]));
        }
        if (const auto &a = assistant::numbers_after(Test::fan_response); done(Test::fan_response) && a[0] != none) {
            next(N_("print fan"));
            w.add(" %.2f s, ", a[0] / 1000.0);
            w.text(N_("lead"));
            if (a[1] == 0) {
                w.add(" ");
                w.text(N_("Off")); // comme le détail et l'écran du ventilateur
            } else {
                w.add(" %.1f s", a[1] / 10.0);
            }
        }
        if (const auto &a = assistant::numbers_after(Test::accel_limit); done(Test::accel_limit) && (a[0] != none || a[1] != none)) {
            next(N_("max accel."));
            for (uint8_t i = 0; i < 2; ++i) { // CALIB-15 : « -- » comme le détail, jamais la limite M201 déjà réglée
                w.add(i ? ", %c " : " %c ", "XY"[i]);
                w.scaled(a[i], 1);
            }
            w.add(" mm/s\xC2\xB2");
        }
        if (const auto &a = assistant::numbers_after(Test::shaper_check); done(Test::shaper_check) && (a[0] != none || a[1] != none)) {
            next(N_("filter removes"));
            for (uint8_t i = 0; i < 2; ++i) {
                w.add(i ? ", %c " : " %c ", "XY"[i]);
                w.scaled(a[i], 1, " %");
            }
        }
        // Pose de l'accéléromètre, vérification du filtre : la raison d'un échec, jamais un « échec » seul
        if ((flow.started & test_bit(Test::accel_mount)) && assistant::result(Test::accel_mount) == Result::failed) {
            w.label(N_("Accelerometer:"));
            if (!mount_reason(w) && !accel_refusal(Test::accel_mount, w)) {
                w.text(N_("not measured"));
            }
        }
        if ((flow.started & test_bit(Test::shaper_check)) && assistant::result(Test::shaper_check) == Result::failed) {
            w.label(N_("Filter check:"));
            if (!shaper_reason(w) && !accel_refusal(Test::shaper_check, w)) {
                w.text(N_("not measured"));
            }
        }
        if ((flow.started & test_bit(Test::fan_response)) && assistant::result(Test::fan_response) == Result::failed) {
            w.label(N_("Fans:"));
            if (!fan_reason(w)) {
                w.text(N_("not measured"));
            }
        }
        // CAL-2 : amortissement, vitesses critiques, accélération max : la raison de leur écran, au lieu d'un « en échec » sans ligne ;
        // les deux assistants de Prusa n'en gardent pas, ils sont au moins nommés (audit du 22/12, n° 100)
        for (const Test t : { Test::phase_stepping, Test::input_shaper, Test::damping, Test::speed_map, Test::accel_limit }) {
            if ((flow.started & test_bit(t)) && assistant::result(t) == Result::failed) {
                w.add("\n");
                w.text(naming(t).title);
                w.text(N_(": "));
                if (!accel_refusal(t, w)) {
                    w.text(N_("Failed"));
                }
            }
        }
#if HAS_LOADCELL() && HAS_MMU2()
        // CALIB-3 : MPC, PA, température minimale : la raison d'un échec, comme leurs écrans
        for (const Test t : { Test::mpc, Test::pa, Test::min_temp }) {
            if ((flow.started & test_bit(t)) && assistant::result(t) == Result::failed) {
                w.add("\n");
                w.text(naming(t).title);
                w.text(N_(": "));
                if (!measure_reason(t, w)) {
                    w.text(N_("Failed")); // la bobine en échec n'est plus celle de la dernière mesure : pas de raison à donner
                }
            }
        }
#endif
        if (done(Test::fan_response)
            && std::any_of(fan_vibration::last().fans.begin(), fan_vibration::last().fans.end(), [](const auto &f) { return f.verdict == vibration::Verdict::worse; })) {
            w.add("\n");
            w.text(N_("A fan vibrates much more than its reference: imbalance or wear? Touch Fans."));
        }
        if (const auto &a = assistant::numbers_after(Test::nozzle_expansion); done(Test::nozzle_expansion) && a[2] != none) {
            next(N_("nozzle at 250\xC2\xB0""C"));
            w.add(" %+.1f \xC2\xB5m", a[2] / 10.0);
        }
        // MMU muet pendant la série (flash par l'USB avant...) : ses tests sont reportés, pas en échec
        if (const int later = std::popcount(assistant::postponed() & flow.started & still_to_do()); later > 0) { // CALIB-13
            char line[96];
            _("MMU not answering. Tests postponed, still to do: %d.").copyToRAM(line, sizeof(line));
            w.add("\n");
            w.add(line, later);
        }
#if HAS_LOADCELL() && HAS_MMU2()
        // Dilatation de la buse : la raison d'un échec, comme le tube PTFE
        if ((flow.started & test_bit(Test::nozzle_expansion)) && assistant::result(Test::nozzle_expansion) == Result::failed) {
            w.label(N_("Expansion:"));
            w.text(nozzle_expansion_result_text(nozzle_expansion::status()));
        }
        if (done(Test::e_jump)) {
            // L'emplacement qui gagne le plus : F avant → après, et la ligne 0,45 × 0,2 permise (calculée)
            const auto &a = assistant::numbers_after(Test::e_jump);
            const auto &b = assistant::numbers_before(Test::e_jump);
            // Seuls les emplacements que la série a changés comptent : le plus grand écart, pas la plus grande valeur
            size_t best = 0;
            int gain = 0; // un gain nul ne se nomme pas
            for (size_t i = 0; i < a.size(); ++i) {
                // Avant inconnu (il dépendait du PA du fichier) : pas de gain à annoncer (audit du 22/12, n° 39)
                if (a[i] != none && b[i] != none && std::abs(int(a[i]) - int(b[i])) > gain) {
                    best = i;
                    gain = std::abs(int(a[i]) - int(b[i]));
                }
            }
            if (gain > 0) {
                const int before = b[best];
                next(N_("filament accel."));
                w.add(" %d->%d mm/s\xC2\xB2, ", before, int(a[best]));
                w.text(N_("lines"));
                w.add(" %ld->%ld mm/s\xC2\xB2 ", std::lround(e_jump::line_accel(float(before))), std::lround(e_jump::line_accel(float(a[best]))));
                w.text(N_("(estimated)"));
            }
        }
        // Vitesse de la poulie du MMU (N4) : gain mesuré d'un changement d'outil
        if (const auto &a = assistant::numbers_after(Test::mmu_speed); done(Test::mmu_speed) && a[1] != none && a[2] != none && a[2] < a[1]) {
            next(N_("MMU change"));
            w.add(" %+.1f s", (a[2] - a[1]) / 10.0);
        }
        if ((flow.started & test_bit(Test::mmu_speed)) && assistant::result(Test::mmu_speed) == Result::failed) {
            if (const char *why = mmu_speed_result_text(mmu_speed::last().result)) {
                w.label(N_("MMU speed:"));
                w.text(why);
            }
        }
        // Tube PTFE avant (F41) : la raison de l'échec, jamais un « échec » seul
        if ((flow.started & test_bit(Test::mmu_ptfe)) && assistant::result(Test::mmu_ptfe) == Result::failed) {
            w.label(N_("Front PTFE length:"));
            w.text(ptfe_result_text(ptfe::status().result));
        }
#endif
    }

    /// Avancement de la mesure de l'étape (les mêmes chiffres que son écran et la pastille), s'il est connu
    std::optional<uint8_t> step_percent(const calib_registry::Step &s) {
        const auto ratio = [](unsigned step, unsigned steps) -> std::optional<uint8_t> {
            return steps ? std::optional<uint8_t>(uint8_t(std::min(100u, step * 100u / steps))) : std::nullopt;
        };
        switch (s.test) {
        case Test::speed_map:
            return speed_map::is_running() ? std::optional<uint8_t>(speed_map::progress_percent()) : std::nullopt;
        case Test::damping:
            return damping::is_running() ? std::optional<uint8_t>(damping::progress_percent()) : std::nullopt;
#if HAS_LOADCELL() && HAS_MMU2()
        case Test::nozzle_expansion:
            return nozzle_expansion::is_running() ? std::optional<uint8_t>(nozzle_expansion::progress_percent()) : std::nullopt;
#endif
        case Test::fan_response: // CALIB-17 : les deux parties de M2001 V en un seul avancement
            if (fan_vibration::is_running() || fan_response::is_running()) {
                return fan_measure_percent(assistant::accelerometer() == Accelerometer::yes);
            }
            return std::nullopt;
        case Test::accel_limit:
            return accel_limit::is_running() ? std::optional<uint8_t>(accel_limit::progress_percent()) : std::nullopt;
        case Test::accel_mount:
            return accel_mount::is_running() ? std::optional<uint8_t>(accel_mount::progress_percent()) : std::nullopt;
        case Test::shaper_check:
            return shaper_check::is_running() ? std::optional<uint8_t>(shaper_check::progress_percent()) : std::nullopt;
#if HAS_LOADCELL() && HAS_MMU2()
        case Test::mpc:
            if (const mpc::TuneStatus st = mpc::tune_status(); st.running) {
                return st.progress;
            }
            return std::nullopt;
        case Test::pa:
            if (const pa::Status st = pa::status(); pa::is_running() && st.phase == pa::Phase::measuring) {
                return ratio(st.step, st.steps);
            }
            return std::nullopt;
        case Test::min_temp:
            if (const calib::Status st = calib::status(); calib::is_running() && st.phase == calib::Phase::measuring) {
                return ratio(st.step, st.steps);
            }
            return std::nullopt;
        case Test::e_jump:
            if (const e_jump::Status st = e_jump::status(); e_jump::is_running() && st.phase == e_jump::Phase::measuring) {
                return ratio(st.step, st.steps);
            }
            return std::nullopt;
        case Test::mmu_speed:
            return mmu_speed::is_running() ? ratio(mmu_speed::last().step, mmu_speed::cycles) : std::nullopt;
#endif
        default:
            return std::nullopt;
        }
    }

    /// Une phrase publiée par la mesure, traduite, avec ses nombres
    void add_line(Writer &w, const live::Line &l) {
        char format[96];
        _(l.msgid).copyToRAM(format, sizeof(format));
        w.add(format, int(l.a), int(l.b), int(l.c));
    }

    /// Pendant la série (retour du 23/11 : « voir plus en détail ce que l'imprimante fait ») : l'étape et le temps qui reste,
    /// '\0', puis ce que fait l'imprimante en clair, remplacé par la valeur mesurée dès qu'elle existe
    void build_running(const assistant::Progress &p, Writer &w) {
        // « Test 3 sur 8 », « reste ~12 min » (son nom et son avancement sont sur sa tuile), puis la phrase ou la valeur, puis ce
        // qu'on attend de vous s'il y a la place (CALIB-10, audit du 22/12, n° 97)
        char format[48];
        _("Test %d of %d").copyToRAM(format, sizeof(format));
        w.add(format, p.index + 1, int(p.count));
        // Temps restant : les étapes de cette série, puis les tests pas encore lancés (série « Chauffe » après l'accéléromètre)
        const unsigned left = assistant::remaining_minutes() + calib_registry::minutes(flow.mask & ~flow.started, assistant::context(), redo_tests());
        if (left > 0) {
            _("~%d min left").copyToRAM(format, sizeof(format));
            w.add("\n");
            w.add(format, int(left));
        }
        w.add("%c", '\0');
        char wizard[32];
        prusa_live(wizard, sizeof(wizard)); // input shaper, phase stepping : l'assistant de Prusa
        if (flow.skip_index == p.index && flow.skip_runs == p.runs) {
            w.text(N_("Stopping this test, then the next one..."));
        } else if (wizard[0]) {
            w.add("%s", wizard);
        } else if (const live::Line v = live::value(); v.msgid) {
            add_line(w, v);
        } else if (const live::Line l = live::now(); l.msgid) {
            add_line(w, l);
        } else {
            w.text(N_("You may leave: the progress stays at the top."));
        }
        if (calib_registry::entry(p.step.test).needs & calib_registry::filament) {
            _("spool %d").copyToRAM(format, sizeof(format));
            w.add(" \xC2\xB7 ");
            w.add(format, p.step.slot + 1);
        }
        w.add("\n");
        w.text(attachable && flow.stage == Stage::accel_run ? N_("Stay close: the accelerometer comes off after this.") : N_("Nothing for you to do for now."));
    }

    /// Le détail d'un test du bilan ; vrai pour le refaire
    bool show_details(Test test) {
        const std::span<char> text = message_text(); // la boîte le lit tant qu'elle est ouverte ; ventilateurs : une ligne chacun
        Writer w(text);
        w.text(naming(test).title); // la boîte cachait sa tuile : on ne savait plus de quel test elle parle
        w.add("\n");
        build_details(test, w);
        // CALIB-14 : un test pas lancé dans cette session est « passé », quoi qu'ait donné une série d'avant
        const bool can_retry = !(flow.started & test_bit(test)) || assistant::result(test) != Result::ok;
        const PhaseResponses responses = can_retry ? PhaseResponses { Response::Retry, Response::Ok, Response::_none, Response::_none } : Responses_Ok;
        return MsgBoxInfo(string_view_utf8::MakeRAM(text.data()), responses, can_retry ? 1 : 0) == Response::Retry; // « OK » par défaut
    }

    /// Retour de l'en-tête : la proposition et le bilan se referment (« Plus tard »), une session en cours continue
    void leave() {
        if (flow.stage == Stage::propose || flow.stage == Stage::summary) {
            flow.stage = Stage::idle;
        }
        Screens::Access()->close_screen();
    }

} // namespace

bool calibration_prompt_at_boot() {
    const uint16_t signature = calib_registry::signature();
    if (assistant::offered_signature() == signature) {
        return false; // déjà proposée pour ces versions : plus jamais avant la prochaine mise à jour qui en change une
    }
    // Calibration rapide : seulement les essentielles à refaire (une avancée changée ne rouvre pas l'assistant)
    const uint32_t mask = calib_registry::proposed(assistant::context(), assistant::records()) & calib_registry::essential_mask();
    if (!mask) {
        return false;
    }
    assistant::set_offered_signature(signature); // une seule fois, quoi qu'on réponde (« Fermer » : plus tard, depuis Réglages)
    flow = Flow { .stage = Stage::propose, .boot = true, .mask = mask, .offered = mask };
    return true;
}

bool calibration_assistant_active() {
    return flow.stage != Stage::idle && flow.stage != Stage::propose && flow.stage != Stage::summary;
}

bool calibration_series_running() {
    return assistant::progress().running;
}

namespace {
    ScreenFactory::Creator curves_opened; ///< écran de la mesure ouvert depuis la tuile de l'étape en cours
} // namespace

void calibration_follow() {
    // Série finie pendant qu'on est ailleurs : l'imprimante n'est plus « occupée », le bilan attend (audit du 22/12, n° 29). Pas
    // celle à l'accéléromètre : il est encore à retirer
    if ((flow.stage == Stage::cell_run || flow.stage == Stage::bed_full) && run_finished()) {
        flow.stage = Stage::summary;
    }
    // L'assistant montre lui-même chaque étape en clair (retour du 23/11) ; l'écran d'une mesure, ouvert depuis sa
    // tuile pour ses courbes, revient à l'assistant quand l'étape change ou que la série finit
    static uint32_t followed_step = 0; ///< (séries << 8 | étape) + 1 de l'étape en cours ; 0 : pas de série
    const assistant::Progress p = assistant::progress();
    const uint32_t step = p.running ? (uint32_t(p.runs) << 8 | p.index) + 1 : 0;
    if (step == followed_step) {
        return;
    }
    followed_step = step;
    Screens &screens = *Screens::Access();
    if (curves_opened.func && screens.IsScreenOpened(curves_opened)) {
        screens.close_screen();
    }
    curves_opened = {};
}

bool confirm_stop_measure() {
    if (!calibration_series_running()) {
        stop_asked();
        return true;
    }
    const assistant::Progress p = assistant::progress();
    if (!confirm(_("Stop this measurement? The assistant goes on with the next one."), style::Tone::danger, ui::tr(N_("Stop this one")), ui::tr(N_("Keep measuring")))) {
        return false;
    }
    // CALIB-4 : la mesure a pu finir pendant la question. L'assistant n'arrête que l'étape vue, et seulement si sa mesure
    // tourne (stop_current()) ; jamais l'arrêt de l'écran, qui resterait posé et ferait échouer la mesure suivante
    if (const assistant::Progress now = assistant::progress(); now.running && now.runs == p.runs && now.index == p.index) {
        flow.skip_index = p.index; // redemandé tant qu'elle n'a pas commencé, comme « Passer ce test »
        flow.skip_runs = p.runs;
        assistant::request_skip(p.index); // « passée » au bilan, pas un échec
        stop_asked();
    }
    return false;
}

void keep_wizard_aborted() {
    const assistant::Progress p = assistant::progress();
    if (p.running && flow.skip_index == p.index && flow.skip_runs == p.runs) {
        abort_prusa_wizard(); // comme update() de l'assistant pour une étape passée
    }
}

string_view_utf8 calibration_assistant_name() {
    const assistant::Progress p = assistant::progress();
    return p.running ? _(name_of(p.step.test)) : _("Calibration");
}

// ---- Écran ----

ScreenCalibAssistant::ScreenCalibAssistant()
    : ScreenCalibAssistant(std::make_index_sequence<AssistantModel::cells>()) {}

template <size_t... I>
ScreenCalibAssistant::ScreenCalibAssistant(std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<AssistantModel, draw_assistant>, &model, &model.chrome, style::page_area)
    , header(this, _("Calibration"), true, leave)
    , tiles { ui::Zone(this, assistant_tile(I, AssistantModel::cells, 1), uint8_t(tag_body + I))... }
    , button_a(this, foot_button(0), tag_a)
    , button_b(this, foot_button(1), tag_b)
    , button_c(this, foot_button(2), tag_c)
    , turn(this, assistant_button(model, assistant_turn), tag_turn)
    , tabs(this, section_tab())
    , busy_ms(ticks_ms()) {
    ClrMenuTimeoutClose(); // l'assistant attend l'utilisateur ou une longue série
    if (flow.stage == Stage::idle) {
        flow = Flow { .stage = Stage::propose }; // calibration rapide
        flow.mask = flow.offered = tests_to_offer(); // ce qui n'est pas encore fait
    }
    update();
}

ScreenCalibAssistant::~ScreenCalibAssistant() {
    if (motors_held) {
        sleep::hold_motors(false);
    }
}

void ScreenCalibAssistant::update() {
    // Origine prise avant de demander de fixer l'accéléromètre (M1989 H) : les moteurs restent alimentés jusqu'à la
    // fin de ses tests, sinon elle se perdrait et serait refaite accéléromètre fixé (retour du 23/11)
    const bool hold = flow.stage == Stage::cooling || flow.stage == Stage::sock_off || flow.stage == Stage::attach || flow.stage == Stage::checking
        || flow.stage == Stage::accel_run;
    if (hold != motors_held) {
        motors_held = hold;
        sleep::hold_motors(hold);
    }
    if (flow.stage != Stage::cooling || marlin_vars().is_processing.get()) {
        busy_ms = ticks_ms();
    }
    switch (flow.stage) {
    case Stage::cooling:
        // La consigne suivante vient seule, l'origine de M1989 H finie depuis 1 s (demandée à l'instant, is_processing peut l'ignorer
        // encore) : la tête ne bouge plus. CORE One L : la suite bouge la tête, un toucher la demande
        if (attachable && cold() && ticks_ms() - busy_ms >= 1000) {
            after_cooling();
            gesture::screen_epoch.changed(); // un toucher posé avant visait « Continuer », pas « C'est retiré »
            sound::play(SoundType::single_beep); // l'attente a pu durer des minutes
        }
        break;
    case Stage::checking:
        if (assistant::check_count() != flow.checks_at_request) {
            switch (assistant::check_result()) {
            case assistant::Check::ok:
                flow.check_failed = false;
                run_part(true);
                break;
            case assistant::Check::no_accelerometer:
                flow.check_failed = true;
                flow.stage = Stage::attach;
                break;
            case assistant::Check::not_homed:
                flow.stage = Stage::rehome;
                break;
            case assistant::Check::hot:
                // Pas enter_cooling() : update() tourne aussi sous sa question, qui s'y rouvrirait sans fin (audit du 22/12, n° 3) ;
                // et l'origine est faite (vérifiée avant la buse), rien ne palpe
                if (try_gcode("M1989 H")) {
                    flow.stage = Stage::cooling;
                }
                break;
            default:
                flow.cancelled = true; // impression partie : fin de la session, le retrait d'abord (UI-42)
                next_after_accel();
                break;
            }
        }
        break;
    case Stage::accel_run:
        if (run_finished()) {
            after_accel_part();
        }
        break;
    case Stage::cell_run:
        if (run_finished()) {
            flow.stage = Stage::summary;
        } else if (!flow.cancelled && assistant::progress().bed_full) {
            flow.stage = Stage::bed_full;
        }
        break;
    case Stage::bed_full:
        if (!assistant::progress().bed_full) {
            flow.stage = Stage::cell_run; // M1989 C lu par Marlin : l'étape repart
        }
        break;
    default:
        break;
    }

    const bool running_stage = flow.stage == Stage::accel_run || flow.stage == Stage::cell_run;
    const assistant::Progress p = assistant::progress();
    const bool skipping = running_stage && p.running && flow.skip_index == p.index && flow.skip_runs == p.runs;
    if (skipping) {
        assistant::request_skip(p.index); // l'étape pas encore commencée (chargement) s'arrêtera dès son début
    }
    if (running_stage && (flow.cancelled || skipping)) {
        if (flow.cancelled && p.running) {
            // À chaque tour (ECR-1) : annulé avant le départ de M1989 R (Marlin occupé) ou pendant un chargement, la
            // série l'apprend dès qu'elle tourne, la mesure dès qu'elle commence
            assistant::request_cancel();
        }
        abort_prusa_wizard(); // à chaque tour : une phase sans « Abandonner » passe vite
    }

    // Redessiné seulement si ce qui est affiché change
    const auto wizard = running_stage ? prusa_wizard() : std::nullopt;
    const bool cooling = flow.stage == Stage::cooling; // la température n'est affichée que là
    // Pendant la série : ce que publie la mesure (phrase, valeur) et son avancement
    const live::Line now = running_stage ? live::now() : live::Line {};
    const live::Line value = running_stage ? live::value() : live::Line {};
    const uint32_t percent = running_stage && p.running ? step_percent(p.step).value_or(0xff) : 0u;
    uint32_t key = 2166136261u;
    for (const uint32_t v : { uint32_t(flow.stage), uint32_t(flow.cancelled), uint32_t(flow.check_failed), uint32_t(cooling ? uint16_t(nozzle()) : 0), uint32_t(cooling && cold()),
             uint32_t(cooling && marlin_vars().is_processing.get()), uint32_t(p.running), uint32_t(p.index), uint32_t(p.runs), flow.mask, flow.started, uint32_t(skipping),
             uint32_t(reinterpret_cast<uintptr_t>(now.msgid)), uint32_t(now.a), uint32_t(now.b), uint32_t(now.c), uint32_t(reinterpret_cast<uintptr_t>(value.msgid)),
             uint32_t(value.a), uint32_t(value.b), uint32_t(value.c), percent, uint32_t(marlin_client::is_printing()),
             wizard ? uint32_t(wizard->phase) | uint32_t(wizard->data[0]) << 8 | uint32_t(wizard->data[2]) << 16 | uint32_t(wizard->data[3]) << 24 : 0u }) {
        key = (key ^ v) * 16777619u;
    }
    if (key != shown_key) {
        shown_key = key;
        show();
    }
}

void ScreenCalibAssistant::show() {
    bool in_place = false; // texte déjà écrit dans info_text
    const assistant::Progress p = assistant::progress();
    const calib_registry::Context ctx = assistant::context();
    const auto records = assistant::records();

    // Une ou deux lignes au-dessus des tuiles pour la proposition, la série et le bilan ; les consignes, sur toute la hauteur
    const bool wide = !(flow.stage == Stage::idle || flow.stage == Stage::propose || flow.stage == Stage::accel_run || flow.stage == Stage::cell_run
        || flow.stage == Stage::summary);
    const size_t shown = map_tiles(ctx);
    const bool series = flow.stage == Stage::accel_run || flow.stage == Stage::cell_run;
    constexpr uint8_t per_page = AssistantModel::cells;
    const uint8_t pages = assistant_pages(shown);
    if (const uint16_t step = uint16_t(p.runs << 8 | p.index); series && p.running && step != followed) {
        followed = step; // une étape commence : sa page, une fois (on peut en regarder une autre ensuite)
        for (size_t i = 0; i < shown; ++i) {
            flow.page = entries[tile_entry[i]].test == p.step.test ? uint8_t(i / per_page) : flow.page;
        }
    }
    if (flow.stage == Stage::summary && !flow.summary_seen) {
        flow.summary_seen = true;
        flow.page = 0; // la page du premier échec, sinon la première : celle de la dernière étape le cachait (n° 98)
        for (size_t i = 0; i < shown; ++i) {
            if (const Test test = entries[tile_entry[i]].test; (flow.started & test_bit(test)) && assistant::result(test) == Result::failed) {
                flow.page = uint8_t(i / per_page);
                break;
            }
        }
    }
    flow.page = std::min<uint8_t>(flow.page, pages - 1);
    const size_t first = size_t(flow.page) * per_page;
    if (wide != model.wide || shown != tests_shown || flow.page != shown_page) {
        model.wide = wide;
        tests_shown = shown;
        shown_page = flow.page;
        model.tile_count = uint8_t(std::min<size_t>(shown - first, per_page));
        model.page = flow.page;
        model.pages = pages;
        turn.set_visible(!wide && pages > 1);
        for (uint8_t i = 0; i < AssistantModel::cells; ++i) {
            tiles[i].set_visible(!wide && i < model.tile_count);
            tiles[i].move(assistant_tile(i, model.tile_count, pages));
        }
        if (const window_t *focused = get_focused_child_window(); !wide && pages > 1 && focused && !focused->IsVisible()) {
            turn.SetFocus(); // la case ciblée n'existe pas sur cette page
        }
        mark(style::page); // tout le contenu d'un flux
    }

    // Tuiles ; celle du test en cours dit où il en est : « En cours · 54 % », à la fin d'info_text
    const auto percent = series && p.running ? step_percent(p.step) : std::nullopt;
    const std::span<char> words = series ? std::span<char>(info_text).first(info_text.size() - running_size) : std::span<char>(info_text);
    char *const running_text = info_text.data() + words.size();
    for (size_t i = 0; i < model.tile_count; ++i) {
        const Entry &e = entries[tile_entry[first + i]];
        const TileView v = tile_view(e, ctx, records[size_t(e.test)], p);
        const Naming n = naming(e.test);
        AssistantModel::Tile tile { .name = ui::tr(n.title), .sub = ui::tr(v.sub ? v.sub : n.sub), .mark = v.mark, .checked = v.checked };
        const bool counted = v.mark == Mark::running && percent;
        if (counted) {
            Writer w(std::span<char>(running_text, running_size));
            w.text(v.sub);
            w.add(" \xC2\xB7 %d %%", int(*percent));
            tile.sub = ui::raw(running_text);
        }
        if (counted || !(tile == model.tiles[i])) {
            model.tiles[i] = tile;
            mark(assistant_tile(uint8_t(i), model.tile_count, pages));
        }
        tiles[i].enable(v.active, !calib_registry::applicable(e, ctx) ? ui::why::not_needed : flow.stage == Stage::summary ? ui::why::other
                                                                                                                           : ui::why::details_later);
    }

    // Texte
    string_view_utf8 text;
    switch (flow.stage) {
    case Stage::idle:
    case Stage::propose: {
        // Ce qui sera lancé et sa durée ; dessous (calibration rapide), ce qui vous est demandé
        [[maybe_unused]] const uint32_t cold = flow.mask & cold_tests(), heat = flow.mask & heat_tests(); // INDX : pas de « heat »
        // TRADA-3, CALIB-12 : une ligne du menu ouvre ce test seul : son nom et sa durée
        char alone[40] = "";
        if (flow.extra && flow.mask == flow.extra) {
            _(naming(Test(std::countr_zero(flow.extra))).title).copyToRAM(alone, sizeof(alone));
        }
        const int minutes = calib_registry::minutes(flow.mask, ctx, redo_tests());
        text = !flow.mask ? (flow.offered || flow.extra ? _("Nothing chosen. Touch a test to add it.") : _("Everything is done. Touch a test to redo it."))
            : alone[0]    ? _("%s: about %d min").formatted(info_params, alone, minutes)
            : flow.boot   ? _("New in this firmware. Tests: %d, about %d min").formatted(info_params, std::popcount(flow.mask), minutes)
            : flow.quick  ? _("Tests to do: %d, about %d min").formatted(info_params, std::popcount(flow.mask), minutes)
#if HAS_LOADCELL() && HAS_MMU2()
                          : _("Cold: %d, ~%d min \xC2\xB7 Hot: %d, ~%d min")
                                .formatted(info_params, std::popcount(cold), int(calib_registry::minutes(cold, ctx)), std::popcount(heat), int(calib_registry::minutes(heat, ctx, redo_tests())));
#else
                          : _("Accel. tests: %d, ~%d min").formatted(info_params, std::popcount(cold), int(calib_registry::minutes(cold, ctx))); // INDX : pas de série « Chauffe »
#endif
        Writer w(info_text);
        w.view(text);
        if (flow.mask) {
            w.add("\n");
            w.text(attachable && (flow.mask & accel_tests()) ? N_("You will clip the accelerometer on, then remove it.") : N_("Touch a test to add or remove it."));
        }
        in_place = true;
        break;
    }
    // Les consignes : le geste, puis ses étapes, une par ligne (« Titre\n1. … »)
    case Stage::ask_accel:
        text = _("Do you have the accelerometer?\nIt is the sensor of the input shaper kit.\nIt is clipped on the nozzle only during its tests.\nWithout it, its tests are not done.");
        break;
    case Stage::cooling:
        text = (!cold() ? (attachable ? _("The nozzle is cooling: %d\xC2\xB0""C\nWait until it is below 40\xC2\xB0""C.\nThe fan helps it.\nYou attach the accelerometer after that.")
                                      : _("The nozzle is cooling: %d\xC2\xB0""C\nWait until it is below 40\xC2\xB0""C.\nThe fan helps it.\nThe accelerometer tests start after that."))
                   : marlin_vars().is_processing.get() ? _("The nozzle is cold: %d\xC2\xB0""C\nThe head is finding its position. Please wait.")
                                                       : _("The nozzle is cold: %d\xC2\xB0""C\nYou can touch it. Continue."))
                   .formatted(info_params, int(nozzle()));
        break;
    case Stage::sock_off:
        text = _("Remove the silicone sock\nPull it off the nozzle.\nKeep it: it goes back on afterwards.");
        break;
    case Stage::attach:
        if (flow.mount_failed) {
            Writer w(info_text);
            w.text(N_("Attach the accelerometer again"));
            w.add("\n");
            if (!mount_reason(w) && !accel_refusal(Test::accel_mount, w)) {
                w.text(N_("Measurement failed."));
            }
            in_place = true;
            break;
        }
        text = !attachable       ? _("The accelerometer does not answer\nIt is inside the printhead.\nTry again, or skip its tests.")
            : flow.check_failed ? _("The accelerometer does not answer\n1. Check that it is clipped on the nozzle.\n2. Check that its cable is plugged in.")
                                 : _("Attach the accelerometer\n1. Clip it on the nozzle, flat and firm.\n2. Plug its cable into the board.");
        break;
    case Stage::checking:
        text = _("Checking the accelerometer\nThis takes a few seconds.");
        break;
    case Stage::rehome:
        text = attachable ? _("The head lost its position\n1. Remove the accelerometer from the nozzle.\n2. The head finds its position again.\n3. You attach the accelerometer again.")
                          : _("The head lost its position\nContinue: it finds it again.");
        break;
    case Stage::accel_run:
    case Stage::cell_run:
        if (flow.cancelled) {
            text = _("Cancelling...");
        } else if (!p.running) {
            text = _("Starting...");
        } else {
            Writer w(words); // la page le lit jusqu'au prochain show()
            build_running(p, w);
            in_place = true;
        }
        break;
    case Stage::detach:
    {
        // La buse est encore froide : le bon moment ; rien ne chauffe avant « C'est fait ». Plateau vide demandé en même
        // temps quand la suite imprime (une question de moins)
        const uint32_t rest = flow.cancelled ? 0u : rest_after_accel();
        const char *steps[3] = { N_("Take it off the nozzle.") };
        int count = 1;
        if (has_sock()) {
            steps[count++] = N_("Put the silicone sock back on the nozzle.");
        }
        if (rest & bed_tests()) {
            steps[count++] = N_("Empty and clean the bed.");
        }
        Writer w(info_text);
        w.text(N_("Remove the accelerometer"));
        for (int i = 0; i < count; ++i) {
            w.add("\n");
            if (count > 1) {
                w.add("%d. ", i + 1);
            }
            w.text(steps[i]);
        }
        if (rest || has_sock()) {
            w.add("\n");
            w.text(N_("The nozzle heats only after that."));
        }
        in_place = true;
        break;
    }
    case Stage::bed:
        text = _("Empty the bed\n1. Remove everything from it.\n2. Check that it is clean.\nEach test prints in its own place on it.");
        break;
    case Stage::bed_full:
        text = _("The bed is full\nCareful: the nozzle and the bed are hot.\n1. Remove the test prints.\n2. Put the clean sheet back.");
        break;
    case Stage::summary: {
        Writer w(info_text); // le bilan complet : « Bilan »
        build_summary(w, true);
        in_place = true;
        break;
    }
    }
    if (!in_place) {
        const size_t n = text.copyToRAM(words.data(), words.size() - 1);
        words[n + 1] = '\0'; // « Démarrage... » : rien au-dessus des tuiles
    }
    if (char *const body = wide ? std::strchr(info_text.data(), '\n') : nullptr) {
        *body = '\0'; // le titre et le reste : deux textes dans le même tampon
        model.title = ui::raw(info_text.data());
        model.title_lines = uint8_t(text::wrap(info_text.data(), note_w, assistant_title_lines, '\n', style::font_title));
        model.info = ui::raw(body + 1);
        model.tone = flow.stage == Stage::bed_full || (flow.stage == Stage::attach && (flow.mount_failed || flow.check_failed || !attachable)) ? style::Tone::warning : style::Tone::neutral;
        mark(layout::body(0));
    } else {
        // Pendant la série, d'abord l'étape et le temps qui reste, dans le pied, sur l'avancement de toute la série
        char *const info = info_text.data() + (series ? std::strlen(info_text.data()) + 1 : 0);
        model.foot.note = ui::raw(info_text.data());
        model.foot.percent = p.running && p.count ? int8_t((p.index * 100 + percent.value_or(0)) / p.count) : int8_t(-1);
        char *end = info; // les lignes de trop (plusieurs pages) : retirées, pas « ... »
        for (uint8_t line = 0; end && line < assistant_info_lines(pages); ++line) {
            end = std::strchr(end + (line ? 1 : 0), '\n');
        }
        if (end) {
            *end = '\0';
        }
        model.info = ui::raw(info);
        mark(layout::top(style::page, assistant_info_lines(pages) * style::line_h(style::font_body)));
        if (series) {
            mark(assistant_button(model, 0));
        }
    }

    // Boutons (nullptr : caché)
    struct Buttons {
        const char *a = nullptr;
        const char *b = nullptr;
        const char *c = nullptr;
        bool a_enabled = true;
        bool b_enabled = true;
        bool c_enabled = true;
        ui::Look c_look = ui::Look::outline;
    };
    Buttons s;
    const bool printing = marlin_client::is_printing();
    switch (flow.stage) {
    case Stage::idle:
    case Stage::propose:
        // Pas de série pendant une impression (start_session le refuse aussi) : boutons éteints, leur toucher le dit
        if (flow.quick) { // calibration rapide : tout à la suite, d'un seul bouton
            s = { N_("Start"), nullptr, N_("Close"), flow.mask != 0 && !printing };
            break;
        }
        // Tout à la suite, ou une seule série, avec ses tests cochés ; fermer : la flèche de l'en-tête
#if HAS_LOADCELL() && HAS_MMU2()
        s = { N_("Start all"), N_("Run cold tests"), N_("Run hot tests"), flow.mask != 0 && !printing, (flow.mask & cold_tests()) != 0 && !printing,
            (flow.mask & heat_tests()) != 0 && !printing, ui::Look::raised };
#else
        s = { N_("Start"), nullptr, N_("Close"), (flow.mask & cold_tests()) != 0 && !printing }; // INDX : pas de série « Chauffe »
#endif
        break;
    case Stage::ask_accel:
        s = { N_("I have it"), N_("I don't have it"), N_("Cancel") };
        break;
    case Stage::cooling:
        s = { N_("Continue"), nullptr, N_("Cancel"), cold() && !marlin_vars().is_processing.get() };
        break;
    case Stage::sock_off:
        s = { N_("It's removed"), nullptr, N_("Cancel") };
        break;
    case Stage::attach:
        s = { attachable ? N_("It's attached") : N_("Retry"), N_("Skip its tests"), N_("Cancel") };
        break;
    case Stage::checking:
        s = { nullptr, nullptr, N_("Cancel") };
        break;
    case Stage::rehome:
        s = { attachable ? N_("It's removed") : N_("Continue"), nullptr, N_("Cancel") };
        break;
    case Stage::bed:
        s = { N_("It's done"), nullptr, N_("Cancel") };
        break;
    case Stage::bed_full:
        s = { N_("It's done"), nullptr, N_("Stop everything") };
        break;
    case Stage::accel_run:
    case Stage::cell_run:
        s = { nullptr, N_("Skip this test"), N_("Stop everything") };
        break;
    case Stage::detach:
        s = { N_("It's done") };
        break;
    case Stage::summary:
        s = { failed_mask() ? static_cast<const char *>(N_("Redo the failed ones")) : nullptr, N_("See the summary"), N_("Close"), !printing }; // « Fermer » : un repli, en dernière colonne comme avant la série
        break;
    }
    // Libellés posés au changement d'étape seulement ; un bouton sans libellé est caché
    ui::Zone *const zones[] = { &button_a, &button_b, &button_c };
    if (const uint8_t stage_key = uint8_t(flow.stage); stage_key != buttons_stage) {
        buttons_stage = stage_key;
        stage_shown_ms = ticks_ms();
        const char *const labels[] = { s.a, s.b, s.c };
        const ui::Look looks[] = { ui::Look::primary, ui::Look::raised, s.c_look };
        for (uint8_t i = 0; i < std::size(labels); ++i) {
            model.foot.buttons[i] = labels[i] ? ui::ButtonSpec { .label = ui::tr(labels[i]), .look = looks[i] } : ui::ButtonSpec {};
            zones[i]->set_visible(labels[i] != nullptr);
        }
        mark(layout::footer);
    }
    model.foot.busy = series;
    for (uint8_t i = 0; i < std::size(zones); ++i) {
        zones[i]->move(assistant_button(model, i)); // la place dépend des boutons présents, et de « 1/3 »
    }
    const bool enabled[] = {
        s.a && s.a_enabled,
        series ? (!flow.cancelled && p.running && assistant::can_skip() && (flow.skip_index != p.index || flow.skip_runs != p.runs)) : (s.b && s.b_enabled),
        s.c_enabled && !(flow.cancelled && series),
    };
    const char *const why = printing                                ? ui::why::printing
        : flow.stage == Stage::idle || flow.stage == Stage::propose ? ui::why::choose_test
        : flow.stage == Stage::cooling && !cold()                   ? ui::why::nozzle_hot
                                                                    : ui::why::busy;
    for (uint8_t i = 0; i < std::size(enabled); ++i) {
        zones[i]->enable(enabled[i], why); // marque sa place si elle change
        model.foot.enabled = uint8_t(enabled[i] ? model.foot.enabled | 1u << i : model.foot.enabled & ~(1u << i));
    }
    // La molette part du bouton utile de l'étape (au bilan, « Fermer » : « Refaire les échecs » fait bouger la machine) ; « Continuer » le reprend dès qu'il devient possible. NAV-2 : pas à la
    // proposition, où « Démarrer » suit les tests cochés : cocher ou décocher laisse la molette sur sa tuile (un bouton
    // éteint sous elle la passe au suivant, Zone::enable)
    const bool follow_a = flow.stage != Stage::idle && flow.stage != Stage::propose && flow.stage != Stage::summary;
    if (const uint8_t want = uint8_t(buttons_stage ^ (follow_a && s.a && s.a_enabled ? 0x40 : 0)); focus_stage != want) {
        focus_stage = want;
        (s.a && s.a_enabled && flow.stage != Stage::summary ? button_a : (!series && s.b && s.b_enabled && flow.stage == Stage::propose ? button_b : (s.c ? button_c : button_b))).SetFocus();
    }
}

void ScreenCalibAssistant::turn_page(int by) {
    const uint8_t pages = assistant_pages(tests_shown);
    if (!model.wide && pages > 1) {
        flow.page = uint8_t((flow.page + pages + by) % pages);
        show();
    }
}

void ScreenCalibAssistant::clicked(uint8_t tag) {
    if (tag < tag_body && ticks_ms() - stage_shown_ms < foot_guard_ms) { // les boutons du pied (tag_foot + colonne)
        return; // NAV-20 : étape nouvelle depuis moins de 400 ms : un second appui à l'aveugle ne la valide pas
    }
    if (tag == tag_turn) {
        turn_page(1);
        return;
    }
    if (tag >= tag_body && tag - tag_body < model.tile_count) {
        const Entry &e = entries[tile_entry[size_t(flow.page) * AssistantModel::cells + (tag - tag_body)]];
        if (!e.automatic) {
#if HAS_LOADCELL() && HAS_MMU2() // INDX : aucun test à la main (tous de la série « Chauffe »)
            // Tests à la main : l'écran de la mesure, lancée par l'utilisateur (accélération du filament N-04, avec la
            // première bobine ; vitesse de la poulie U-03), sinon la pièce imprimée à mesurer (équerrage)
            const uint8_t spools = assistant::context().spools;
            const uint8_t first = spools ? uint8_t(std::countr_zero(unsigned(spools))) : uint8_t(0);
            // CALIB-16 : la bobine dans la buse d'abord (M2000 l'exige), comme la ligne du menu
            if (const ScreenFactory::Creator screen = step_screen({ e.test, e.test == Test::e_jump ? e_jump_slot(first) : first }); screen.func) {
                Screens::Access()->Open(screen);
            } else {
                open_screen<ScreenSkew>();
            }
#endif
        } else if (flow.stage == Stage::propose) {
            flow.mask ^= test_bit(e.test); // cocher ou décocher (passer avant le lancement)
        } else if (flow.stage == Stage::summary && e.test == Test::input_shaper && (flow.started & test_bit(e.test)) && assistant::result(e.test) == Result::ok) {
            Screens::Access()->Open(ScreenFactory::Screen<ScreenShaper>); // ses chiffres, avec les courbes
        } else if (flow.stage == Stage::summary && show_details(e.test)) {
            start_session(flow.session, calib_registry::retry_mask(e.test, flow.started, assistant::result), false);
        } else if (const assistant::Progress p = assistant::progress(); p.running && p.step.test == e.test) {
            curves_opened = step_screen(p.step); // l'écran de la mesure en cours, avec ses courbes
            if (curves_opened.func) {
                Screens::Access()->Open(curves_opened);
            }
        }
        return;
    }
    switch (flow.stage) {
    case Stage::idle:
    case Stage::propose:
        if (tag == tag_a) {
            // Sans « Avez-vous un accéléromètre ? » s'il est déjà déclaré : « Fixez l'accéléromètre » a son « Passer »
            start_session(flow.offered, flow.mask, false);
#if HAS_LOADCELL() && HAS_MMU2()
        } else if (!flow.quick) {
            const uint32_t series = tag == tag_b ? cold_tests() : heat_tests();
            start_session(flow.offered & series, flow.mask & series, false);
#endif
        } else if (tag == tag_c) {
            flow.stage = Stage::idle;
            Screens::Access()->close_screen();
        }
        break;
    case Stage::ask_accel:
        if (tag == tag_a) {
            assistant::set_accelerometer(Accelerometer::yes);
            enter_cooling();
        } else if (tag == tag_b) {
            assistant::set_accelerometer(Accelerometer::no);
            flow.mask &= ~accel_tests();
            flow.session &= ~accel_tests();
            next_after_accel();
        } else {
            cancel();
        }
        break;
    case Stage::cooling:
        if (tag == tag_a && cold() && !marlin_vars().is_processing.get()) {
            after_cooling();
        } else if (tag == tag_c) {
            cancel();
        }
        break;
    case Stage::sock_off:
        if (tag == tag_a) {
            flow.stage = Stage::attach;
        } else {
            cancel();
        }
        break;
    case Stage::attach:
        if (tag == tag_a) {
            start_check();
        } else if (tag == tag_b) {
            flow.mask &= ~accel_tests(); // passés : ils restent à faire pour la prochaine fois
            next_after_accel();
        } else {
            cancel();
        }
        break;
    case Stage::rehome:
        if (tag == tag_a) {
            accelerometer_removed(); // demandé par le texte de l'étape
            enter_cooling();
        } else {
            cancel();
        }
        break;
    case Stage::detach:
        accelerometer_removed();
        next_after_accel(true); // le plateau vide était demandé avec le retrait (texte de l'étape)
        break;
    case Stage::bed:
        if (tag == tag_a) {
            run_part(false);
        } else {
            cancel();
        }
        break;
    case Stage::bed_full:
        if (tag == tag_a) {
            try_gcode("M1989 C"); // plateau nettoyé : l'étape en attente repart (update() revient à la série)
        } else {
            cancel();
        }
        break;
    case Stage::accel_run:
    case Stage::cell_run:
        if (tag == tag_b && !flow.cancelled && assistant::can_skip()) {
            const assistant::Progress p = assistant::progress();
            flow.skip_index = p.index;
            flow.skip_runs = p.runs;
            assistant::request_skip(p.index);
        } else if (tag == tag_c) {
            cancel();
        }
        break;
    case Stage::checking:
        if (tag == tag_c) {
            cancel();
        }
        break;
    case Stage::summary:
        if (tag == tag_a) {
            if (const uint32_t mask = failed_mask()) {
                start_session(flow.session, mask, false);
            }
        } else if (tag == tag_b) {
            // Le bilan complet : gains, raisons des échecs, alertes (la ligne de l'écran n'en montre que le compte)
            const std::span<char> summary = message_text(); // + la raison d'un échec du tube PTFE et de la dilatation de la buse, l'alerte des ventilateurs
            Writer w(summary);
            build_summary(w);
            MsgBoxInfo(string_view_utf8::MakeRAM(summary.data()), Responses_Ok);
        } else {
            flow.stage = Stage::idle;
            Screens::Access()->close_screen();
        }
        break;
    }
}

void ScreenCalibAssistant::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;
    case GUI_event_t::CHILD_CLICK:
        clicked(static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param)));
        update();
        return;
    case GUI_event_t::HELD_RELEASED:
        if (!GetFirstDialog()) {
            leave();
            return;
        }
        break;
    case GUI_event_t::TOUCH_SWIPE_UP:
    case GUI_event_t::TOUCH_SWIPE_DOWN:
        if (!GetFirstDialog()) {
            turn_page(event == GUI_event_t::TOUCH_SWIPE_UP ? 1 : -1);
        }
        break;
    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

// ---- Calibrage de l'imprimante ----

void open_calibration_assistant(bool quick, uint32_t only) {
    if (flow.stage == Stage::idle || flow.stage == Stage::propose || (flow.stage == Stage::summary && flow.summary_seen)) {
        // Proposition repartie de zéro ; une ligne du menu : ce test seul, coché à la main (par bobine : celles qui restent,
        // toutes s'il n'en reste aucune, CALIB-11)
        flow = Flow { .stage = Stage::propose, .quick = quick, .extra = only };
        flow.mask = only ? only : tests_to_offer();
        flow.offered = only ? 0 : flow.mask;
    }
    open_screen<ScreenCalibAssistant>();
}

namespace {
    /// Essentielles applicables ici, toutes les bobines comprises : la durée de la calibration rapide faite en entier
    uint16_t quick_minutes() {
        const calib_registry::Context ctx = assistant::context();
        const auto records = assistant::records();
        const uint32_t mask = calib_registry::select(ctx, records, false) & calib_registry::essential_mask();
        return calib_registry::minutes(mask, ctx, mask);
    }

    /// Libellé d'une calibration du menu (essentielle, ou par bobine dans les avancées) : nom simple, puis le terme de
    /// Prusa et la durée (%d)
    const char *calib_label(Test test) {
        switch (test) {
        case Test::accel_mount:
            return N_("Accelerometer mount\nFlat and firm, ~%d min");
        case Test::phase_stepping:
            return N_("Motor vibrations\nPhase stepping, ~%d min");
        case Test::input_shaper:
            return N_("Ringing on prints\nInput shaper, ~%d min");
        case Test::mpc:
            return N_("Nozzle heating\nMPC model, ~%d min");
        case Test::mmu_ptfe:
            return N_("MMU tube length\nFront PTFE, ~%d min");
        case Test::pa:
            return N_("Sharp corners\nPA, ~%d min per spool");
        default:
            return name_of(test);
        }
    }
} // namespace

MI_CALIB_ASSISTANT::MI_CALIB_ASSISTANT()
    : IWindowMenuItem({}, &img::wizard_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {
    SetLabel(_("Quick calibration\nEssential tests in a row, ~%d min").formatted(label_params, int(quick_minutes())));
}

void MI_CALIB_ASSISTANT::click(IWindowMenu &) {
    open_calibration_assistant(true);
}

MI_CALIB_TEST::MI_CALIB_TEST(Test test)
    : IWindowMenuItem({}, Rect16::Width_t(14 * style::char_w(style::font_body)), nullptr, is_enabled_t::yes, is_hidden_t::no)
    , test(test) {
    SetIconId(&img::wizard_16x16);
    SetLabel(_(calib_label(test)).formatted(label_params, int(calib_registry::entry(test).minutes)));
    set_is_hidden(!calib_registry::applicable(calib_registry::entry(test), assistant::context()));
}

// style-debut: valeur à droite d'une ligne de liste, peinte par l'élément de Prusa (gabarit « liste », T102)
void MI_CALIB_TEST::printExtension(Rect16 extension_rect, Color color_text, Color color_back, ropfn) const {
    // État : fait (et quand), à faire, échec ; par bobine, celles qui restent
    const calib_registry::Context ctx = assistant::context();
    const Entry &e = calib_registry::entry(test);
    const calib_registry::Record r = assistant::record(test);
    const bool per_spool = e.needs & calib_registry::filament;
    const int left = per_spool ? std::popcount(unsigned(calib_registry::spools_to_measure(test, ctx, false))) : 0;
    const bool done = per_spool ? left == 0 : !calib_registry::outdated(e, r);
    char text[24];
    char format[24];
    if (done) {
        _("Done %02d/%02d").copyToRAM(format, sizeof(format));
        if (r.date && !per_spool) { // par bobine : la date gardée peut être celle d'une autre bobine (audit du 22/12, n° 102)
            const time_t now_local = time_tools::get_local_time();
            const time_t local = time_t(r.date) + (now_local != time_tools::invalid_time ? now_local - time(nullptr) : 0); // date gardée en UTC
            struct tm tm;
            localtime_r(&local, &tm);
            snprintf(text, sizeof(text), format, tm.tm_mday, tm.tm_mon + 1);
        } else { // sans date, le même mot que ses voisines, le premier de la traduction : « Done » de Prusa se dit « Fini » (n° 137)
            snprintf(text, sizeof(text), "%.*s", int(strcspn(format, " ")), format);
        }
    } else if (per_spool) {
        _("%d to do").copyToRAM(format, sizeof(format));
        snprintf(text, sizeof(text), format, left);
    } else {
        _(r.result == Result::failed ? "Failed" : "To do").copyToRAM(text, sizeof(text));
    }
    render_text_align(extension_rect, string_view_utf8::MakeRAM(text), Font::small, color_back, color_text, GuiDefaults::MenuPaddingItems, Align_t::RightCenter(), false); // style: police des valeurs des listes de Prusa
}
// style-fin

void MI_CALIB_TEST::click(IWindowMenu &) {
#if HAS_LOADCELL() && HAS_MMU2()
    if (test == Test::mmu_ptfe && !calibration_assistant_active()) {
        open_screen<ScreenPtfe>(); // retour du 20/12 : son résultat et un bouton, pas les tuiles des autres calibrations
        return;
    }
#endif
    open_calibration_assistant(true, test_bit(test));
}

MI_CALIB_ALL::MI_CALIB_ALL()
    : IWindowMenuItem(_("All calibrations\nEvery test, by series"), &img::wizard_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_CALIB_ALL::click(IWindowMenu &) {
    open_calibration_assistant(false);
}

MI_ACCELEROMETER::MI_ACCELEROMETER()
    : WI_ICON_SWITCH_OFF_ON_t(assistant::accelerometer() == Accelerometer::yes, _("Accelerometer available\nIts tests are offered"), &img::wizard_16x16) {}

void MI_ACCELEROMETER::OnChange(size_t) {
    assistant::set_accelerometer(value() ? Accelerometer::yes : Accelerometer::no);
}

} // namespace od3d
