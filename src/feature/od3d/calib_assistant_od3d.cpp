/// @file
#include "calib_assistant_od3d.hpp"
#include <option/has_attachable_accelerometer.h>

#include "accelerometer_od3d.hpp"
#include "damping_od3d.hpp"
#include "fan_response_od3d.hpp"
#include "lookahead_od3d.hpp"
#include "live_od3d.hpp"
#include "shaper_curve_od3d.hpp"
#include "speed_map_od3d.hpp"
#include "ui_sounds_od3d.hpp"
#include "vibration_od3d.hpp"
#include <option/has_indx.h>
#include <option/has_loadcell.h>
#include <option/has_mmu2.h>
#include <option/has_toolchanger.h>
#if HAS_LOADCELL() && HAS_MMU2() // série « Chauffe » (MPC, MMU, cellule de charge) : pas sur l'INDX
    #include <feature/bedlevel/bedlevel.h>
    #include "e_jump_od3d.hpp"
    #include "filament_memory_od3d.hpp"
    #include "measure_session_od3d.hpp"
    #include "mpc_control_od3d.hpp"
    #include "mmu_speed_od3d.hpp"
    #include "mmu_usb_od3d.hpp"
    #include "mpc_od3d.hpp"
    #include "nozzle_expansion_od3d.hpp"
    #include "pa_od3d.hpp"
    #include "plate_od3d.hpp"
    #include "ptfe_od3d.hpp"
    #include "spool_calib_od3d.hpp"
    #include <common/mapi/parking.hpp>
    #include <feature/nozzle_thermal_compensation/nozzle_thermal_compensation.hpp>
    #include <feature/prusa/MMU2/mmu2_mk4.h>
#endif

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <optional>
#include <tuple>

#include <common/marlin_server.hpp>
#include <common/marlin_vars.hpp>
#include <config_store/store_instance.hpp>
#include <filament.hpp>
#include <i18n.h>
#include <Marlin/src/gcode/gcode.h>
#include <Marlin/src/gcode/queue.h>
#include <Marlin/src/module/motion.h>
#include <Marlin/src/module/planner.h>
#include <Marlin/src/module/temperature.h>
#include <test_result.hpp>
#include <tool_index.hpp>
#include <utils/string_builder.hpp>
#include <feature/od3d/store_od3d.hpp>

namespace od3d::calib_assistant {

using namespace calib_registry;

namespace {

    constexpr size_t max_steps = 32;
    std::array<Step, max_steps> steps;
    std::atomic<uint8_t> step_count = 0;
    std::atomic<uint8_t> current = 0;
    std::atomic<bool> running = false;
    std::atomic<bool> cancel_requested = false;
    std::atomic<bool> bed_full = false; ///< série en pause : plus de place sur le plateau, l'utilisateur le nettoie (M1989 C)
    std::atomic<uint8_t> skip_index = 0xff; ///< étape passée par l'utilisateur (0xff : aucune)
    std::atomic<uint16_t> runs = 0;
    std::array<std::atomic<Result>, max_tests> results {};
    uint32_t run_mask = 0;
    std::atomic<uint32_t> postponed_mask = 0; ///< tests reportés, le MMU indisponible jusqu'à la fin de la série
    std::atomic<uint32_t> lost_mask = 0; ///< tests à refaire : l'accéléromètre a cessé de répondre pendant le premier
    std::atomic<bool> accel_lost = false; ///< accel::note_lost() pendant l'étape en cours
    Context run_ctx; ///< l'imprimante au début de la série

    std::array<Numbers, max_tests> before_numbers;
    std::array<Numbers, max_tests> after_numbers;

    std::atomic<Check> last_check = Check::none;
    std::atomic<uint16_t> checks = 0;

    /// Résultat de Prusa avant son étape (input shaper, phase stepping) : remis si l'étape est annulée
    TestResult prusa_before = TestResult::unknown;

#if HAS_LOADCELL() && HAS_MMU2()
    /// Chargement de la bobine avant le PA, F5, F6, M2000, ou déchargement avant le tube PTFE (mis en file d'injection,
    /// lu après le retour de M1989)
    char load_sequence[128];
#endif

    bool cold() {
#if HAS_TOOLCHANGER()
        // IC-11 : la tête prise (une tête posée lit -1 °C) ; sans tête, toutes (celle que la série prendra garde sa
        // consigne au dock)
        const auto tool_cold = [](PhysicalToolIndex tool) {
            return nozzle_cold(Temperature::degHotend(tool), Temperature::degTargetHotend(tool));
        };
        if (const auto tool = PhysicalToolIndex::currently_selected_opt()) {
            return tool_cold(*tool);
        }
        for (const PhysicalToolIndex tool : PhysicalToolIndex::all()) {
            if (!tool_cold(tool)) {
                return false;
            }
        }
        return true;
#else
        return nozzle_cold(Temperature::degHotend(0), Temperature::degTargetHotend(0));
#endif
    }

    uint32_t now() {
        const time_t t = time(nullptr);
        return t > 1'600'000'000 ? uint32_t(t) : 0; // heure pas encore reçue : inconnue
    }

    std::optional<TestResult> prusa_result(Test test) {
        switch (test) {
        case Test::input_shaper:
            return config_store().selftest_result_input_shaper_calibration.get();
        case Test::phase_stepping:
            return config_store().selftest_result_phase_stepping.get();
        default:
            return std::nullopt;
        }
    }

    void set_prusa_result(Test test, TestResult r) {
        if (test == Test::input_shaper) {
            config_store().selftest_result_input_shaper_calibration.set(r);
        } else if (test == Test::phase_stepping) {
            config_store().selftest_result_phase_stepping.set(r);
        }
    }

    bool succeeded(const Step &s) {
        switch (s.test) {
        case Test::input_shaper:
        case Test::phase_stepping: {
            const TestResult r = *prusa_result(s.test);
            if (r == TestResult::unknown) {
                set_prusa_result(s.test, prusa_before); // annulée : l'état de Prusa d'avant
            }
            return r == TestResult::passed;
        }
        case Test::speed_map:
            return speed_map::status() == speed_map::Status::done;
        case Test::damping:
            return damping::status() == damping::Status::done;
#if HAS_LOADCELL() && HAS_MMU2()
        case Test::mpc:
            return mpc::tune_status().phase == mpc::Phase::done;
        case Test::pa: {
            const pa::Status st = pa::status();
            return st.phase == pa::Phase::done && st.slot == s.slot;
        }
        case Test::mmu_ptfe:
            return ptfe::status().result == ptfe::Result::saved;
#endif
        case Test::fan_response: { // vibrations mesurées, ou refusées sans accéléromètre ni buse froide (accéléromètre passé :
                                   // le temps de montée suffit, le bilan dit « non mesurée »)
            const fan_vibration::Status v = fan_vibration::status();
#if HAS_INDX()
            return v == fan_vibration::Status::done; // pas de temps de montée (M2001, IC-7) : les vibrations seules
#else
            return fan_response::status() == fan_response::Status::done
                && (v == fan_vibration::Status::done || v == fan_vibration::Status::no_accelerometer || v == fan_vibration::Status::hot_nozzle);
#endif
        }
        case Test::accel_limit:
            return accel_limit::status() == accel_limit::Status::done;
        case Test::accel_mount: // pose correcte : tourné, de travers ou mal fixé, c'est un échec avec sa raison au bilan
            return accel_mount::passed();
        case Test::shaper_check: // un axe filtré au moins, aucun dont le filtre ne retire presque plus rien
            return shaper_check::passed();
#if HAS_LOADCELL() && HAS_MMU2()
        case Test::nozzle_expansion:
            return nozzle_expansion::status() == nozzle_expansion::Status::saved;
        case Test::e_jump: {
            const e_jump::Status st = e_jump::status();
            return st.phase == e_jump::Phase::done && st.slot == s.slot;
        }
        case Test::mmu_speed:
            return mmu_speed::last().result == mmu_speed::Result::saved;
        case Test::min_temp: {
            const calib::Status st = calib::status();
            return st.phase == calib::Phase::done && st.slot == s.slot;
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
        return false;
    }

    int16_t scaled(float v, float k) {
        return std::isfinite(v) ? int16_t(std::lround(std::clamp(v * k, -32767.f, 32767.f))) : no_value;
    }

    /// Chiffres du test (voir numbers_before()) : avant son étape, ou après son succès
    void capture(const Step &s, Numbers &n, bool after) {
        const Values stored = stored_values(size_t(s.test));
        switch (s.test) {
        case Test::input_shaper:
            break; // M1959 A, qui a le spectre
        case Test::phase_stepping:
            if (!after) {
                std::copy(stored.v.begin(), stored.v.end(), n.begin());
            } // après : M1977
            break;
        case Test::fan_response:
            if (!after) {
#if !HAS_INDX() // INDX : ni temps de montée ni avance (M2001, IC-7), les vibrations seules
                std::copy(stored.v.begin(), stored.v.end(), n.begin()); // temps de montée de la fois d'avant
                n[1] = int16_t(lookahead::fan_lead_ds());
#endif
            } else {
#if !HAS_INDX()
                const fan_response::Result &r = fan_response::result();
                n[0] = scaled(r.rise.rise_s, 1000.f);
                n[1] = int16_t(r.lead_ds);
#endif
                const auto refs = fan_vibration::stored_references(); // écrites par M2001 V : gardées telles quelles
                n[2] = refs[0];
                n[3] = refs[1];
            }
            break;
        case Test::accel_limit: {
            for (uint8_t a = 0; a < accel_limit::axis_count; ++a) {
                if (!after) { // M201 de la machine
                    n[a] = int16_t(std::min<uint32_t>(planner.user_settings.max_acceleration_mm_per_s2[a], INT16_MAX));
                } else {
                    const auto p = accel_limit::proposal(a);
                    n[a] = p ? int16_t(*p) : no_value;
                }
            }
            break;
        }
        case Test::accel_mount:
            if (!after) {
                std::copy(stored.v.begin(), stored.v.end(), n.begin());
            } else {
                const accel_mount::Measurement &m = accel_mount::last();
                n[0] = scaled(m.tilt_deg, 10.f); // 0,1°
                n[1] = scaled(m.share[0], 100.f); // %
                n[2] = scaled(m.share[1], 100.f);
                n[3] = scaled(m.noise_rms, 1000.f); // mm/s²
            }
            break;
        case Test::shaper_check:
            if (!after) {
                std::copy(stored.v.begin(), stored.v.end(), n.begin());
            } else {
                const shaper_check::Measurement &m = shaper_check::last();
                n[0] = scaled(m.reduction[0], 100.f); // % des vibrations retirées par le filtre
                n[1] = scaled(m.reduction[1], 100.f);
                n[2] = m.accel ? int16_t(m.accel) : no_value;
            }
            break;
        case Test::damping:
        case Test::speed_map:
            if (!after) {
                std::copy(stored.v.begin(), stored.v.end(), n.begin());
            } else if (s.test == Test::damping) {
                for (uint8_t a = 0; a < damping::axis_count; ++a) {
                    const auto &res = damping::last().results[a];
                    n[a] = res.found ? scaled(res.zeta, 1000.f) : no_value;
                }
            } else {
                std::array<uint8_t, 16> found;
                n[1] = int16_t(speed_map::critical(speed_map::last(), 0, found));
                n[2] = int16_t(speed_map::critical(speed_map::last(), 1, found));
                n[0] = int16_t(n[1] + n[2]);
            }
            break;
#if HAS_LOADCELL() && HAS_MMU2()
        case Test::mpc:
            if (after || mpc::has_valid_calibration()) {
                const mpc::Params &p = mpc::params();
                n[0] = scaled(p.heater_power, 10.f);
                n[1] = scaled(p.block_heat_capacity, 10.f);
                n[2] = scaled(p.ambient_xfer_coeff, 1000.f);
                n[3] = scaled(p.fan_xfer_coeff, 1000.f);
            }
            break;
        case Test::mmu_ptfe:
            if (after) {
                n[0] = int16_t(ptfe::status().saved_mm);
                n[1] = int16_t(ptfe::status().measured_mm);
            } else if (const uint16_t length = marlin_vars().mmu2_bowden_length.get(); length > 0) {
                n[0] = int16_t(length);
            }
            break;
        case Test::nozzle_expansion: {
            namespace comp = buddy::nozzle_thermal_compensation;
            const int16_t prusa_nm = int16_t(comp::slope_to_nm(comp::prusa_slope_mm_per_c));
            if (!after) {
                if (const uint16_t nm = comp::measured_nm_per_c(comp::current_nozzle_key()); nm > 0) {
                    n[0] = int16_t(std::min<uint16_t>(nm, INT16_MAX)); // sinon : modèle de Prusa
                }
                break;
            }
            const nozzle_expansion::Outcome &o = nozzle_expansion::last().outcome;
            n[0] = scaled(o.slope_mm_per_c, 1e6f);
            n[1] = prusa_nm;
            // Écart avec Prusa à 250 °C, la buse palpée à la référence (170 °C) [0,1 µm]
            n[2] = scaled((o.slope_mm_per_c - comp::prusa_slope_mm_per_c) * (250.f - comp::reference_temperature_c), 1e4f);
            n[3] = scaled(o.hysteresis_mm, 1e4f);
            break;
        }
        case Test::mmu_speed:
            if (after) {
                const mmu_speed::Measurement &m = mmu_speed::last();
                const mmu_speed::Saved saved = mmu_speed::saved();
                n[0] = m.speed;
                n[1] = int16_t(saved.prusa_ds);
                n[2] = int16_t(saved.cycle_ds);
                const auto passed = std::find(m.passed.begin(), m.passed.begin() + mmu_speed::levels.size(), false) - m.passed.begin();
                n[3] = passed ? mmu_speed::levels[passed - 1] : no_value;
            } else {
                n[0] = mmu_speed::speed_of(mmu_speed::saved());
            }
            break;
        case Test::pa:
            if (const pa::Record r = pa::record(s.slot); r.has_k()) {
                n[s.slot % n.size()] = int16_t(r.k_e4);
            }
            break;
        case Test::min_temp:
            if (const calib::Record r = calib::record(s.slot); r.has_min_temperature()) {
                n[s.slot % n.size()] = r.min_temperature;
            }
            break;
        case Test::e_jump: // F de l'emplacement avec son K : la mesure d'avant (ou 120 de Prusa), puis la nouvelle
            n[s.slot % n.size()] = scaled(e_jump::filament_accel_for(s.slot), 1.f);
            break;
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

#if HAS_LOADCELL() && HAS_MMU2()
    /// Consigne du plateau qu'attendra une étape qui imprime ou palpe : celle de la dilatation, sinon celle de la matière
    /// (M1994 et M1996 sans B, comme level_bed())
    int16_t bed_for(const Step &s) {
        if (s.test == Test::nozzle_expansion) {
            return nozzle_expansion::bed_temperature;
        }
        const FilamentTypeParameters m = FilamentType::for_tool(VirtualToolIndex::from_raw(s.slot)).parameters();
        return plate::for_measure(std::clamp<int16_t>(m.heatbed_temperature, 0, session::max_bed_temperature), m.name.data()); // IMP-102
    }
#endif

    void add_result(Test test, Result r) {
        auto &slot = results[size_t(test)];
        slot = fold(slot.load(), r);
    }

    void finish() {
        // Chauffe gardée d'un test au suivant pendant la série (measure_session_od3d.hpp) : coupée à la fin, avant
        // d'écrire (IMP-501)
        if (!marlin_server::is_printing()) {
            Temperature::disable_hotend();
            thermalManager.setTargetBed(0);
        }
        const uint32_t date = now();
        bool any_ok = false, any_failed = false;
        {
            // IMP-501 : tous les enregistrements en une transaction, une seule écriture en flash (14 avant, ~4 s)
            auto transaction = od3d_store().get_backend().transaction_guard();
            for (const Entry &e : entries) {
                if (run_mask & test_bit(e.test)) {
                    const size_t i = size_t(e.test);
                    any_ok |= results[i].load() == Result::ok;
                    any_failed |= results[i].load() == Result::failed;
                    if (!stored_at_step_end(e, results[i].load())) {
                        store_record(i, after_run(stored_record(i), e, results[i].load(), date));
                    }
                }
            }
        }
#if HAS_LOADCELL() && HAS_MMU2()
        session::series_end();
#endif
        bed_full = false;
        running = false;
        ++runs;
        if (any_failed || any_ok) { // une série annulée ou passée en entier : pas de son
            ui_sounds::play(any_failed ? ui_sounds::Cue::error : ui_sounds::Cue::calib_done);
        }
    }

    /// Met en file l'étape i et son repère ; false si elle ne peut pas partir
    bool enqueue(uint8_t i) {
        const Step &s = steps[i];
        live::clear(); // rien de l'étape d'avant à l'écran
        if (s.test == Test::input_shaper) {
            shaper_curve::forget(); // CAL-11 : ni ses courbes ni son « 100 % » pendant la préparation de la mesure suivante
        }
#if HAS_LOADCELL() && HAS_MMU2()
        if (s.test == Test::mmu_ptfe) {
            ptfe::forget(); // le bilan lit le résultat de cette mesure, jamais celui d'une mesure d'avant
        } else if (s.test == Test::mmu_speed) {
            mmu_speed::forget();
        }
#endif
        char gcode[24];
        char marker[16];
        if (!step_gcode(s, gcode) || snprintf(marker, sizeof(marker), "M1989 N%u", unsigned(i)) <= 0) {
            return false;
        }
        if (BUFSIZE - GCodeQueue::length < 2) {
            return false; // la file a été remplie d'ailleurs : l'étape échoue plutôt que de perdre le repère
        }
#if HAS_LOADCELL() && HAS_MMU2()
        // PA, F5, F6, M2000 : bobine pas dans la buse : « Charger dans la buse » de Prusa d'abord (origine si besoin), par
        // la file d'injection qui passe avant ; pour un test qui imprime, au-dessus de la ligne de purge réservée sur le
        // plateau (calib_registry::load_gcode). Tube PTFE, vitesse de la poulie : le test de chargement de Prusa veut
        // l'extrudeur et le sélecteur vides : déchargement d'abord ; de même pour la dilatation de la buse (M2003), si le
        // capteur de l'extrudeur voit du filament
        const auto loaded = VirtualToolIndex::currently_selected_opt();
        const bool prints = s.test == Test::pa || s.test == Test::min_temp;
        const bool needs_load = (prints || s.test == Test::e_jump) && filament_memory::loaded_slot() != s.slot; // F43
        // Tests du MMU à froid : la buse ne chauffe que si un capteur voit vraiment du filament à sortir (retour du 20/12)
        const bool filament_seen = nozzle_expansion::filament_loaded() || MMU2::mmu2.FindaDetectsFilament();
        // Matière inconnue : pas de déchargement, M702 la demanderait en pleine série ; le test refuse de lui-même
        const bool needs_unload = (((s.test == Test::mmu_ptfe || s.test == Test::mmu_speed) && loaded && filament_seen) || (s.test == Test::nozzle_expansion && nozzle_expansion::filament_loaded())) // M2003 : buse vide
            && filament_memory::slot_to_unload();
        if (needs_load || needs_unload) {
            char filament[16];
            StringBuilder sb(filament);
            const FilamentType type = FilamentType::for_tool(VirtualToolIndex::from_raw(s.slot));
            type.build_encoded_gcode_param(sb);
            std::optional<Spot> spot;
            if (needs_load && prints) {
                const auto purge = session::purge_start(); // réservée jusqu'à la purge du test
                if (!purge) {
                    return false; // plateau plein (session::series_full())
                }
                spot = Spot { purge->x, purge->y, session::purge_z };
            }
            const auto loaded_type = loaded ? FilamentType::for_tool(*loaded) : FilamentType::none;
            const int16_t nozzle = load_temperature(loaded_type ? std::optional<int16_t>(loaded_type.parameters().nozzle_temperature) : std::nullopt,
                type.parameters().nozzle_temperature);
            const bool ok = needs_unload ? snprintf(load_sequence, sizeof(load_sequence), "G28 O I\nG27 W2\nM702 W2") > 0
                                         : load_gcode(s.slot, sb.str(), nozzle, spot, load_sequence);
            if (!ok || !marlin_server::inject(GCodeLiteral { .gcode = ConstexprString::from_str_unsafe(load_sequence) })) {
                return false;
            }
            live::set(needs_unload ? N_("Unloading: this test needs an empty nozzle") : N_("Loading slot %d into the nozzle"), s.slot + 1);
        }
#endif
        if (!marlin_server::enqueue_gcode_try(gcode) || !marlin_server::enqueue_gcode_try(marker)) {
            return false;
        }
#if HAS_LOADCELL() && HAS_MMU2()
        // Le plateau chauffe pendant ce qui ne le mesure pas (chargement, tests du MMU à froid) pour l'étape qui l'attendra
        if (const auto j = bed_step(std::span<const Step>(steps.data(), size_t(step_count)), i, needs_load || needs_unload)) {
            thermalManager.setTargetBed(bed_for(steps[*j]));
        }
#endif
        capture(s, before_numbers[size_t(s.test)], false);
        // Rien ne tourne avant le retour de M1989 : le résultat lu à la fin sera celui de cette étape, pas d'avant
        if (const auto r = prusa_result(s.test)) {
            prusa_before = *r;
            set_prusa_result(s.test, TestResult::unknown);
        }
        return true;
    }

#if HAS_LOADCELL() && HAS_MMU2()
    /// L'étape a besoin du MMU maintenant : elle le pilote, charge par lui, ou doit vider la buse par lui
    bool needs_mmu(const Step &s) {
        return uses_mmu(entry(s.test), run_ctx) || (run_ctx.mmu && s.test == Test::nozzle_expansion && nozzle_expansion::filament_loaded());
    }

    /// Le MMU répond (pas en M709 S2 pour son flash par l'USB, pas en train de se connecter ou en erreur de liaison)
    bool mmu_available() {
        return MMU2::mmu2.Enabled() && !mmu_usb::active();
    }

    bool step_cancelled() {
        return cancel_requested || skip_index == current;
    }

    /// Plus de place sur le plateau : série en pause, l'utilisateur va y mettre les mains. La tête était restée 10 mm au-dessus du
    /// dernier motif : avant, le garage de la fin d'une impression de Prusa (lift_head(), park_head()) : plateau descendu, puis
    /// tête au fond ; les chauffes restent (audit du 22/12, n° 36). false : annulée ou passée pendant ce trajet, pas de pause
    bool pause_bed_full() {
        if (!axes_need_homing()) {
            mapi::ParkingPosition away = mapi::get_parking_position(mapi::ParkPosition::print_end);
            away.z = mapi::ParkingPosition::AtLeast { .above_print = Z_NOZZLE_PARK_RISE, .absolute = Z_NOZZLE_PARK_POINT_MIN };
            mapi::park(away);
        }
        bed_full = !step_cancelled();
        return bed_full;
    }
#endif

    /// Lance l'étape i, ou la suivante qui peut partir ; sinon fin de la série
    void start(uint8_t i) {
        while (i < step_count) {
            current = i;
            // Un aperçu ouvert aussi : chaque mesure y refuserait, après un chargement pour rien (audit du 22/12, n° 31)
            if (cancel_requested || marlin_server::is_printing() || !marlin_server::printer_idle()) {
                for (; i < step_count; ++i) {
                    add_result(steps[i].test, Result::skipped);
                }
                break;
            }
#if HAS_LOADCELL() && HAS_MMU2()
            // MMU indisponible (flash par l'USB avant...) : l'étape passe à la fin, les autres tournent ; toujours
            // indisponible à son tour : reportée (passée, reste à faire), jamais un échec
            if (needs_mmu(steps[i]) && !mmu_available()) {
                if (!steps[i].deferred) {
                    defer(std::span<Step>(steps.data(), size_t(step_count)), i);
                    continue; // l'étape i est maintenant la suivante
                }
                add_result(steps[i].test, Result::skipped);
                postponed_mask = postponed_mask | test_bit(steps[i].test);
                ++i;
                continue;
            }
#endif
            // Buse froide exigée (accéléromètre sur la buse) : refusée sans rien bouger
            if ((entry(steps[i].test).needs & cold_nozzle) && !cold()) {
                add_result(steps[i].test, Result::failed);
                ++i;
                continue;
            }
            accel_lost = false;
            if (enqueue(i)) {
                return;
            }
#if HAS_LOADCELL() && HAS_MMU2()
            if (session::series_full() && !cancel_requested && pause_bed_full()) {
                return; // pas de place pour la purge de son chargement : M1989 C la relance, plateau nettoyé
            }
#endif
            add_result(steps[i].test, cancel_requested || skip_index == i ? Result::skipped : Result::failed);
            ++i;
        }
        finish();
    }

} // namespace

// ---- Mémoire et réglages ----

Context context() {
    Context ctx;
    ctx.accelerometer = accelerometer();
    ctx.accelerometer_clipped = HAS_ATTACHABLE_ACCELEROMETER();
#if HAS_LOADCELL() && HAS_MMU2()
    ctx.mmu = config_store().mmu2_enabled.get();
    ctx.mpc = od3d_store().od3d_mpc_enabled.get(); // M-16
    std::array<int16_t, VirtualToolIndex::count> bed {}, nozzle {};
    for (uint8_t i = 0; i < VirtualToolIndex::count; ++i) {
        const VirtualToolIndex tool = VirtualToolIndex::from_raw(i);
        const FilamentType type = FilamentType::for_tool(tool);
        const FilamentTypeParameters p = type.parameters();
        if (tool.is_enabled() && type && !p.is_flexible) { // M-09 : jamais de mesure sur un flexible
            ctx.spools |= uint8_t(1u << i);
        }
        bed[i] = p.heatbed_temperature;
        nozzle[i] = p.nozzle_temperature;
        // Déjà mesuré pour la bobine en place (effacé au changement de bobine) : pas refait sans le demander
        const uint8_t bit = uint8_t(1u << i);
        ctx.measured[size_t(Test::pa)] |= pa::measured(i) ? bit : 0; // même critère que le PA automatique
        ctx.measured[size_t(Test::min_temp)] |= calib::record(i).has_min_temperature() ? bit : 0;
        ctx.measured[size_t(Test::e_jump)] |= e_jump::record(i).has_jump() ? bit : 0;
    }
    ctx.order = spool_order(bed, nozzle, filament_memory::loaded_slot());
#else
    ctx.heated_tests = false; // INDX : série « Accéléromètre » seulement
#endif
    return ctx;
}

namespace {
    /// Tests base_tests et suivants : le config_store n'a plus la place d'un tableau (CS-1 : 2 570 octets pour 2 550
    /// permis avec deux tableaux de plus). Seule leur version est relue (outdated()) : version (6 bits) et résultat
    /// (2 bits) d'un test dans un octet du champ reserved d'un enregistrement de base, deux tests par enregistrement.
    /// Ni date, ni chiffres « avant » pour eux.
    constexpr size_t host_of(size_t i) {
        return (i - base_tests) / 2;
    }
    constexpr unsigned shift_of(size_t i) {
        return 8 * ((i - base_tests) % 2);
    }
    static_assert(host_of(max_tests - 1) < base_tests, "un enregistrement de base pour chaque test en plus");

    /// Empreinte proposée au démarrage : champ reserved du dernier enregistrement de base, libre (pas de place pour un
    /// élément de plus dans le config_store, CS-1) ; after_run() garde reserved
    constexpr size_t signature_host = base_tests - 1;
    static_assert(host_of(max_tests - 1) < signature_host, "l'empreinte ne partage pas un enregistrement des tests en plus");
} // namespace

uint16_t offered_signature() {
    return od3d_store().od3d_calib_done.get(signature_host).reserved;
}

void set_offered_signature(uint16_t signature) {
    Record host = od3d_store().od3d_calib_done.get(signature_host);
    host.reserved = signature;
    od3d_store().od3d_calib_done.set(signature_host, host);
}

Record stored_record(size_t i) {
    if (i < base_tests) {
        return od3d_store().od3d_calib_done.get(i);
    }
    if (i >= max_tests) {
        return Record {};
    }
    const uint8_t byte = uint8_t(od3d_store().od3d_calib_done.get(host_of(i)).reserved >> shift_of(i));
    return Record { .version = uint8_t(byte & 0x3f), .result = Result(byte >> 6) };
}

void store_record(size_t i, const Record &r) {
    if (i < base_tests) {
        od3d_store().od3d_calib_done.set(i, r);
        return;
    }
    if (i >= max_tests) {
        return;
    }
    Record host = od3d_store().od3d_calib_done.get(host_of(i));
    const uint8_t byte = uint8_t(std::min<uint8_t>(r.version, 0x3f) | (uint8_t(r.result) & 3) << 6);
    host.reserved = uint16_t((host.reserved & ~(0xffu << shift_of(i))) | unsigned(byte) << shift_of(i));
    od3d_store().od3d_calib_done.set(host_of(i), host);
}

Values stored_values(size_t i) {
    return i < base_tests ? od3d_store().od3d_calib_values.get(i) : Values {};
}

void store_values(size_t i, const Values &v) {
    if (i < base_tests) {
        od3d_store().od3d_calib_values.set(i, v);
    }
}

Record record(Test test) {
    Record r = stored_record(size_t(test));
#if HAS_LOADCELL() && HAS_MMU2()
    namespace comp = buddy::nozzle_thermal_compensation;
    if (test == Test::nozzle_expansion && !comp::measured_nm_per_c(comp::current_nozzle_key())) {
        r.version = 0; // une pente par type de buse : celle qui est montée n'en a pas, à faire (audit du 22/12, n° 101)
    }
#endif
    return r;
}

std::array<Record, max_tests> records() {
    std::array<Record, max_tests> out;
    for (size_t i = 0; i < max_tests; ++i) {
        out[i] = record(Test(i));
    }
    return out;
}

Accelerometer accelerometer() {
    // CORE One L : l'accéléromètre est dans la tête, il est toujours là (rien à demander)
    return HAS_ATTACHABLE_ACCELEROMETER() ? od3d_store().od3d_accelerometer.get() : Accelerometer::yes;
}

void set_accelerometer(Accelerometer value) {
    od3d_store().od3d_accelerometer.set(value);
}

void record_done(Test test) {
    const size_t i = size_t(test);
    store_record(i, after_run(stored_record(i), entry(test), Result::ok, now()));
}

void on_measured(Test test, uint8_t slot) {
    if (running) {
        return; // en série : step_end(), puis finish()
    }
    // Son écran ne mesure que le temps de montée (M2001 sans V), comme la série sans accéléromètre
    if (test == Test::fan_response ? fan_response::status() == fan_response::Status::done : succeeded({ test, slot })) {
        record_done(test);
    }
}

void on_restored(Test test) {
    const size_t i = size_t(test);
    store_record(i, Record { .reserved = stored_record(i).reserved }); // reserved : l'état d'autres tests
}

void belts_changed() {
    for (uint32_t left = belt_tests | test_bit(Test::skew); left; left &= left - 1) {
        on_restored(Test(std::countr_zero(left)));
    }
#if ENABLED(OD3D_SKEW_CORRECTION_XY)
    od3d_store().od3d_skew_xy.set(0.f); // le portique se remet d'équerre avec les courroies (Prusa oublie aussi son contrôle)
#endif
    set_offered_signature(belts_signature);
}

// ---- Série en cours ----

Progress progress() {
    const uint8_t i = current;
    return Progress { .running = running, .index = i, .count = step_count, .step = steps[i % max_steps], .runs = runs, .bed_full = bed_full };
}

Result result(Test test) {
    return results[size_t(test)].load();
}

uint32_t lost_tests() {
    return lost_mask;
}

uint32_t postponed() {
    return postponed_mask.load();
}

uint16_t remaining_minutes() {
    if (!running) {
        return 0;
    }
    unsigned total = 0;
    uint32_t left = 0;
    for (uint8_t i = current; i < step_count; ++i) {
        total += entry(steps[i % max_steps].test).minutes; // une étape par bobine pour les tests par bobine
        left |= test_bit(steps[i % max_steps].test);
    }
    // CALIB-20 : la même remise que minutes() tant que la dilatation reste à faire (75 min annoncées contre 73)
    total -= std::min(total, overlap_minutes(left));
    return uint16_t(total);
}

#if HAS_LOADCELL() && HAS_MMU2()
bool mmu_in_use() {
    return running && needs_mmu(steps[current % max_steps]);
}
#endif

namespace {
    /// Arrête la mesure de l'étape en cours si elle tourne
    void stop_current() {
        // Seulement la mesure qui tourne : un arrêt demandé avant son début vaudrait aussi pour sa prochaine mesure à la main
        switch (steps[current % max_steps].test) {
        case Test::speed_map:
            if (speed_map::is_running()) {
                speed_map::request_stop();
            }
            break;
        case Test::damping:
            if (damping::is_running()) {
                damping::request_stop();
            }
            break;
#if HAS_LOADCELL() && HAS_MMU2()
        case Test::nozzle_expansion:
            if (nozzle_expansion::is_running()) {
                nozzle_expansion::request_stop();
            }
            break;
        case Test::mpc:
            if (mpc::tune_status().running) {
                mpc::request_cancel();
            }
            break;
        case Test::pa:
            if (pa::is_running()) {
                pa::request_stop();
            }
            break;
        case Test::min_temp:
            if (calib::is_running()) {
                calib::request_stop();
            }
            break;
#endif
        case Test::fan_response:
            if (fan_response::is_running()) {
                fan_response::request_stop();
            } else if (fan_vibration::is_running()) {
                fan_vibration::request_stop();
            }
            break;
        case Test::accel_limit:
            if (accel_limit::is_running()) {
                accel_limit::request_stop();
            }
            break;
        case Test::accel_mount:
            if (accel_mount::is_running()) {
                accel_mount::request_stop();
            }
            break;
        case Test::shaper_check:
            if (shaper_check::is_running()) {
                shaper_check::request_stop();
            }
            break;
#if HAS_LOADCELL() && HAS_MMU2()
        case Test::e_jump:
            if (e_jump::is_running()) {
                e_jump::request_stop();
            }
            break;
        case Test::mmu_speed:
            if (mmu_speed::is_running()) {
                mmu_speed::request_stop(); // entre deux cycles
            }
            break;
#endif
        default:
            break; // assistants de Prusa (input shaper, phase stepping) : leur écran a son « Annuler »
        }
    }
} // namespace

void request_cancel() {
    if (!running) {
        return;
    }
    cancel_requested = true;
    stop_current();
}

} // namespace od3d::calib_assistant

bool od3d::accel::note_lost() {
    calib_assistant::accel_lost = true;
    return calib_assistant::running;
}

namespace od3d::calib_assistant {

bool can_skip() {
    return running && steps[current % max_steps].test != Test::mmu_ptfe; // le tube PTFE ne s'arrête pas en route
}

void request_skip(uint8_t index) {
    if (!can_skip() || index != current) {
        return; // l'étape a déjà changé : la suivante n'est pas passée
    }
    skip_index = index;
    stop_current(); // rien s'il n'a pas encore commencé (chargement) : l'interface redemande à chaque tour
}

const Numbers &numbers_before(Test test) {
    return before_numbers[size_t(test) % max_tests];
}

const Numbers &numbers_after(Test test) {
    return after_numbers[size_t(test) % max_tests];
}

void set_number(Test test, bool after, uint8_t index, int16_t value) {
    if (size_t(test) < max_tests && index < Numbers().size()) {
        (after ? after_numbers : before_numbers)[size_t(test)][index] = value;
    }
}

Check check_result() {
    return last_check;
}

uint16_t check_count() {
    return checks;
}

// ---- M1989 ----

void prepare() {
    if (marlin_server::is_printing()) {
        return;
    }
    // Comme le début de M1959 : chauffe coupée et ventilateur à fond dès maintenant, origine, buse au centre
    Temperature::disable_hotend();
#if HAS_TOOLCHANGER()
    GcodeSuite::G28_no_parser(true, true, true, { .only_if_needed = true, .precise = false });
    // INDX (IC-11) : une seule tête pour toute la série, prise ici comme M1959 (après la levée de Z, IC-6) ; les tests
    // la gardent (accel::take_head ne reprend rien) ; puis le centre par le chemin du parcage de Prusa (IC-1)
    if (!axes_need_homing() && !planner.draining()) {
        if (current_position.z < Z_SIZE / 2) {
            do_blocking_move_to_z(Z_SIZE / 2); // jamais plus près d'une pièce restée sur le plateau
        }
        if (accel::take_head()) {
            if (!cold()) {
                Temperature::set_print_fan_speed(255); // le ventilateur de la tête, sur la buse prise
            }
            std::ignore = accel::move_to(X_BED_SIZE / 2, Y_BED_SIZE / 2, 0.f); // vitesse : celle du parcage de Prusa
        }
    }
#else
    if (Temperature::degHotend(0) >= cold_nozzle_max) {
        Temperature::set_print_fan_speed(255);
    }
    GcodeSuite::G28_no_parser(true, true, true, { .only_if_needed = true, .precise = false });
    if (!axes_need_homing() && !planner.draining()) {
        do_blocking_move_to(X_BED_SIZE / 2, Y_BED_SIZE / 2, accel::measure_height());
    }
#endif
}

void check() {
    Check c = Check::ok;
    if (marlin_server::is_printing()) {
        c = Check::printing;
    } else if (axes_need_homing()) {
        // Avant la buse chaude (CALIB-7) : « hot » refait l'origine par M1989 H, l'accéléromètre encore sur la buse.
        // L'origine se refait sans lui (Prusa ne palpe jamais avec lui)
        c = Check::not_homed;
    } else if (!cold()) {
        c = Check::hot;
    } else if (!accel::ready()) {
        accel::diagnose("M1989 V");
        c = Check::no_accelerometer;
    }
    last_check = c;
    ++checks;
}

void run(uint32_t mask, uint32_t redo) {
    if (running) {
        return;
    }
    if (marlin_server::is_printing()) {
        // IMP-404 : M1989 R tapé à la main ou dans un fichier : rien pendant une impression. Compté (CALIB-4) : partie entre
        // l'appui et ici, l'écran attendrait la fin d'une série qui n'a pas commencé
        for (const Entry &e : entries) {
            if (mask & test_bit(e.test)) {
                results[size_t(e.test)] = Result::skipped;
            }
        }
        ++runs;
        return;
    }
    const Context ctx = context();
    run_ctx = ctx;
    postponed_mask = 0;
    lost_mask = 0;
    step_count = uint8_t(build_steps(mask & automatic_mask(), ctx, steps, redo));
    run_mask = 0;
    for (uint8_t i = 0; i < step_count; ++i) {
        run_mask |= test_bit(steps[i].test);
    }
    for (const Entry &e : entries) {
        if (run_mask & test_bit(e.test)) {
            const size_t t = size_t(e.test);
            results[t] = Result::none;
            before_numbers[t] = no_numbers;
            after_numbers[t] = no_numbers;
            if (e.needs & filament) {
                // CALIB-2 : les bobines déjà mesurées, que la série ne refait pas, gardent leur valeur au bilan (avant et
                // après : rien n'a changé) ; celles de la série n'ont un « après » que si leur mesure réussit
                for (uint8_t slot = 0; slot < no_numbers.size(); ++slot) {
                    if (ctx.spools & (1u << slot)) {
                        capture(Step { e.test, slot }, before_numbers[t], false);
                    }
                }
                after_numbers[t] = before_numbers[t];
            }
        }
    }
    for (uint8_t i = 0; i < step_count; ++i) {
        if (entry(steps[i].test).needs & filament) {
            after_numbers[size_t(steps[i].test)][steps[i].slot % no_numbers.size()] = no_value;
        }
    }
    cancel_requested = false;
    skip_index = 0xff;
    bed_full = false;
#if HAS_LOADCELL() && HAS_MMU2()
    session::series_begin(step_cancelled); // plateau vide et propre confirmé avant (Need::empty_bed)
#endif
    running = true;
    start(0);
}

void step_end(uint8_t index) {
    if (!running || index != current) {
        return; // repère d'une autre série
    }
    const Step &s = steps[index];
    const bool ok = succeeded(s);
#if HAS_LOADCELL() && HAS_MMU2()
    // Pas de place sur le plateau pour son motif : l'utilisateur nettoie, M1989 C relance cette étape
    if (!ok && session::series_full() && !step_cancelled() && pause_bed_full()) {
        return;
    }
#endif
    if (ok) {
        capture(s, after_numbers[size_t(s.test)], true);
    }
    const Result r = ok ? Result::ok : (cancel_requested || skip_index == index ? Result::skipped : Result::failed);
    add_result(s.test, r);
    if (stored_at_step_end(entry(s.test), r)) {
        // Une coupure plus loin dans la série ne le redemande pas (audit du 22/12, n° 103) ; une écriture en flash par test (IMP-501)
        auto transaction = od3d_store().get_backend().transaction_guard();
        record_done(s.test);
        Values kept;
        std::copy_n(after_numbers[size_t(s.test)].begin(), kept.v.size(), kept.v.begin());
        store_values(size_t(s.test), kept); // le « avant » de la fois suivante
    }
    // L'accéléromètre a lâché pendant ce test : les suivants feraient bouger la tête pour rien (essai du 27/12, « il ne répond pas
    // mais en même temps il lance la calibration »)
    const bool lost = r == Result::failed && (entry(s.test).needs & calib_registry::accelerometer) && (accel_lost || !accel::ready());
    if (lost) {
        if (!accel_lost) { // sinon measure_repeat vient de le faire
            char gcode[24] = "";
            (void)step_gcode(s, gcode);
            accel::diagnose(gcode);
        }
        uint32_t mask = 0;
        for (uint8_t i = index; i < step_count; ++i) {
            mask |= test_bit(steps[i].test);
        }
        lost_mask = mask;
    }
    if (lost || stops_series(s.test, r)) {
        // IMP-201 : accéléromètre mal posé, la série s'arrête ; le bilan dit pourquoi, rien d'autre n'est mesuré
        for (uint8_t i = uint8_t(index + 1); i < step_count; ++i) {
            add_result(steps[i].test, Result::skipped);
        }
        finish();
        return;
    }
    start(uint8_t(index + 1));
}

void clean_done() {
    if (!running || !bed_full) {
        return;
    }
    bed_full = false;
#if HAS_LOADCELL() && HAS_MMU2()
    session::series_begin(step_cancelled); // plateau nettoyé : place partout, palpé de nouveau (la plaque a été retirée)
#endif
    start(current);
}

void on_print_start() {
    if (running) {
        bed_full = false;
        start(current); // impression en cours : start() passe les étapes restantes et finit la série
    }
}

void level_bed([[maybe_unused]] uint8_t slot) {
#if HAS_LOADCELL() && HAS_MMU2() // INDX : rien n'est imprimé ni palpé
    if (slot >= VirtualToolIndex::count) {
        return; // CAL-3 : from_raw() hors limites est un écran bleu (M1989 L9 tapé à la main)
    }
    const FilamentType type = FilamentType::for_tool(VirtualToolIndex::from_raw(slot));
    if (!running || !session::in_series() || session::mesh_ready() || marlin_server::is_printing() || !type) {
        return;
    }
    // Comme le G-code de départ de la CORE One : plateau à la température de la matière, buse à sa température de
    // palpage, puis origine, nettoyage et palpage (le plateau entier : rien n'y est encore imprimé)
    const FilamentTypeParameters m = type.parameters();
    const int16_t probe = std::min<int16_t>(m.nozzle_preheat_temperature, m.nozzle_temperature);
    const int16_t bed = plate::for_measure(std::clamp<int16_t>(m.heatbed_temperature, 0, session::max_bed_temperature), m.name.data()); // IMP-102
    session::Session s(cancel_requested);
    thermalManager.setTargetBed(bed); // le plateau chauffe pendant l'origine (comme M140 avant G28 au départ de la CORE One)
    if (s.home(probe) == session::Result::ok && s.heat_bed(bed, probe) == session::Result::ok) {
        // Échec : le test palpera lui-même ; arrêté (« Abandonner » le nettoyage, CALIB-1) : toute la série, sinon chaque
        // test redemanderait
        ubl.g29_nozzle_cleaning_aborted = false; // pas celui d'une série d'avant : « Passer » (CALIB-6) n'arrête que son test
        if (s.level(session::printable_zone(), probe) == session::Result::stopped && ubl.g29_nozzle_cleaning_aborted) {
            cancel_requested = true;
        }
    }
#endif
}

} // namespace od3d::calib_assistant
