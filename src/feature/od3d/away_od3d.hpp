/// @file
/// OneDrop3D (audit du 22/12, n° 2 et 5) : pendant l'impression, la tête part nettoyer la buse (M2031) ou vérifier l'origine
/// (M2032), avec des réglages à elle. Une coupure de courant à ce moment enregistrait la place et les réglages de cet arrêt :
/// au retour, la buse allait en ligne droite de l'essuyeur à la pièce, ou le reste s'imprimait sans nivellement, sans pressure
/// advance et freiné. L'interruption de coupure garde donc ceux d'avant l'arrêt.
#pragma once

#include <feature/input_shaper/input_shaper_config.hpp>
#include <feature/pressure_advance/pressure_advance_config.hpp>
#include <module/motion.h>
#include <module/planner.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>

namespace od3d {

/// Fil de Marlin, planificateur vidé, tête au point d'impression : construit avant le premier mouvement de l'arrêt, détruit de
/// retour à ce point. Le premier compte : l'essuyeur appelé par la vérification de l'origine garde le sien
class AwayFromPrint {
public:
    static constexpr float max_retracted_mm = 2.f; ///< 1 mm à chacun des deux arrêts, l'un dans l'autre

    struct State {
        xyze_pos_t position; ///< native, filament compris
        MachinePosXYZE machine_position; ///< la même, nivellement compris
        float feedrate_mm_s;
        bool leveling;
        user_planner_settings_t settings;
        std::array<std::optional<input_shaper::AxisConfig>, 2> shaper; ///< X, Y
        pressure_advance::Config pressure_advance;
    };

    [[nodiscard]] AwayFromPrint() {
        if (nesting++ == 0) {
            state.position = current_position;
            state.machine_position = planner.get_machine_position_mm();
            state.machine_position.e = current_position.e;
            state.feedrate_mm_s = ::feedrate_mm_s;
            state.leveling = planner.leveling_active;
            state.settings = planner.user_settings;
            state.shaper = { input_shaper::current_config().axis[X_AXIS], input_shaper::current_config().axis[Y_AXIS] };
            state.pressure_advance = pressure_advance::get_axis_e_config();
            away.store(true, std::memory_order_release);
        }
    }
    ~AwayFromPrint() {
        if (--nesting == 0) {
            away.store(false, std::memory_order_release);
        }
    }
    AwayFromPrint(const AwayFromPrint &) = delete;
    AwayFromPrint &operator=(const AwayFromPrint &) = delete;

    /// L'impression avance sans la tête (purge versée dans le bac au lieu d'être tracée) : sa place à elle
    static void set_position(const xyz_pos_t &native) {
        const bool was = away.exchange(false, std::memory_order_acq_rel);
        state.position = current_position;
        state.position.set(native);
        state.machine_position = to_machine_pos(state.position);
        state.machine_position.e = current_position.e;
        away.store(was, std::memory_order_release);
    }

    /// Interruption de coupure : l'état d'avant l'arrêt ; nullptr : la tête est à l'impression
    static const State *current() { return away.load(std::memory_order_acquire) ? &state : nullptr; }

private:
    static inline uint8_t nesting = 0;
    static inline State state {};
    static inline std::atomic<bool> away = false;
};

} // namespace od3d
