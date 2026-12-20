#pragma once

#include <atomic>
#include <optional>

#include "metric.h"
#include "window_event.hpp"
#include "guitypes.hpp"
#include <guiconfig/GuiDefaults.hpp>

/// Returns metric for logging touch events
metric_t *metric_touch_event();

struct TouchscreenEvent {

public:
    static_assert(static_cast<int>(GUI_event_t::_count) < (1 << 6));
    GUI_event_t type : 6 = GUI_event_t::_count;

    static_assert(GuiDefaults::ScreenWidth <= (1 << 10));
    uint16_t pos_x : 10;

    static_assert(GuiDefaults::ScreenHeight <= (1 << 10));
    uint16_t pos_y : 10;

public:
    inline explicit operator bool() const {
        return type != GUI_event_t::_count;
    }
};

// We gotta compress the event data a bit so that it fits into a 4-byte atomic.
// because we're passing it from an ISR
static_assert(sizeof(TouchscreenEvent) <= 4);

class Touchscreen_Base {

public:
    /// Guard that allows passing less precise taps as clicks (disabled by default to prevent accidental clickings)
    /// OneDrop3D (T169a) : sans effet, un toucher est pris à 9 px près partout (od3d::gesture::click_max)
    class LenientClickGuard {

    public:
        LenientClickGuard();
        ~LenientClickGuard();
    };

public:
    bool is_enabled() const;

    virtual void set_enabled(bool set);

    inline bool is_hw_ok() const {
        return is_hw_ok_;
    }

    /// Marks the touchscreen as disabled till the printer is reset.
    /// This is used to disable touchscreen during BSODs, which might casue BSOD loop
    inline void disable_till_reset() {
        is_disabled_till_reset_ = true;
    }

public:
    /// Reads a touchscreen event (and cosumes it)
    TouchscreenEvent get_event();

    /// Returns last detected touchscreen event
    TouchscreenEvent get_last_event() const;

    /// OneDrop3D (interface G) : le doigt posé en ce moment (un seul), pour suivre un glissement (curseur, appui
    /// maintenu) ; nullopt sans contact. Lu dans la tâche de l'interface, comme update().
    std::optional<point_ui16_t> held_point() const {
        if (gesture_recognition_state_ != GestureRecognitionState::active || last_touch_state_.multitouch_point_count != 1) {
            return std::nullopt;
        }
        return last_touch_state_.multitouch_points[0].position;
    }

    /// OneDrop3D (interface G) : où le contact en cours a commencé (valable tant que held_point() en donne un)
    point_ui16_t held_start() const {
        return gesture_start_pos_;
    }

public:
    /// Polling/update event
    void update();

    /// OneDrop3D (T169b) : relevé pendant un long dessin, par le pilote de l'écran pendant ses envois, toutes les 10 ms
    /// au plus : la pose et le lever d'un toucher court ne sont plus perdus. Le geste reconnu attend gui_handle_touch() :
    /// rien n'est distribué pendant le dessin. Fil de l'interface seulement, comme update()
    void update_during_draw();

protected:
    struct TouchPointData {
        point_ui16_t position;
    };
    static constexpr size_t max_touch_points = 2;
    using TouchPointDataArray = std::array<TouchPointData, max_touch_points>;

    struct TouchState {
        TouchPointDataArray multitouch_points;
        size_t multitouch_point_count = 0;

        /// Marks that the touch has been deemed invalid and no events should be emitted
        /// This is used for discarding events caused by an EMC noise
        bool invalidate : 1 = false;
    };

protected:
    /// Updates the touch state variable based on current data from the touchscreen
    virtual void update_impl(TouchState &touch_state) = 0;

protected:
    bool is_hw_ok_ : 1 = false;

    bool is_disabled_till_reset_ : 1 = false;

private:
    void recognize_gesture();

private:
    TouchState last_touch_state_;
    std::atomic<TouchscreenEvent> last_event_;
    std::atomic<bool> is_last_event_consumed_ = true;
    std::atomic<uint8_t> lenient_click_allowed_ = 0;

private:
    enum class GestureRecognitionState {
        idle, ///< No touch input currently
        active, ///< We're in a valid state, recognition is running
        invalid, ///< We've pressed multiple points, invalid gesture
    };
    GestureRecognitionState gesture_recognition_state_ = GestureRecognitionState::idle;
    point_ui16_t gesture_start_pos_;
    uint32_t gesture_start_ms_ = 0; ///< OneDrop3D : durée du contact, pour le balayage
    uint32_t draw_poll_ms_ = 0; ///< OneDrop3D (T169b) : dernier relevé pendant un dessin
    uint32_t gesture_epoch_ = 0; ///< OneDrop3D : l'écran que l'utilisateur voyait à la pose (od3d::gesture::screen_epoch)
    uint32_t event_epoch_ = 0; ///< OneDrop3D : celui du geste en attente de distribution
};
