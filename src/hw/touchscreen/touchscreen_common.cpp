#include "touchscreen_common.hpp"
#include "touchscreen.hpp"
#include <gui/od3d/gesture_od3d.hpp>
#include <gui/od3d/perf_od3d.hpp>
#include <option/has_od3d_ui.h>
#if HAS_OD3D_UI()
    #include <gui/od3d/sleep_gui_od3d.hpp>
#endif
#include <timing.h>
#include <logging/log.hpp>
#include <bsod/bsod.h>
#include <feature/activity_tracker/activity_tracker.hpp>
#include <leds/led_manager.hpp>

LOG_COMPONENT_DEF(Touch, logging::Severity::info);

METRIC_DEF(metric_touch_event_, "touch_evt", METRIC_VALUE_STRING, 0, METRIC_ENABLED);
METRIC_DEF(metric_touch_pos, "touch_pos", METRIC_VALUE_CUSTOM, 0, METRIC_ENABLED);

metric_t *metric_touch_event() {
    return &metric_touch_event_;
}

Touchscreen_Base::LenientClickGuard::LenientClickGuard() {
    touchscreen.lenient_click_allowed_++;
}
Touchscreen_Base::LenientClickGuard::~LenientClickGuard() {
    touchscreen.lenient_click_allowed_--;
}

bool Touchscreen_Base::is_enabled() const {
    // !!! is_disabled_till_reset_ check must be before config_store
    return !is_disabled_till_reset_ && config_store().touch_enabled.get();
}

void Touchscreen_Base::set_enabled(bool set) {
    if (set == is_enabled()) {
        return;
    }

    config_store().touch_enabled.set(set);
    metric_record_string(metric_touch_event(), "set_enabled %i", set);
    log_info(Touch, "set enabled %i", set);
}

TouchscreenEvent Touchscreen_Base::get_event() {
    if (is_last_event_consumed_) {
        return TouchscreenEvent();
    }

    is_last_event_consumed_ = true;

    // A touch on a dark display only wakes it up, the user could not see what they were touching
    // OneDrop3D (F39) : éteint par la veille, le toucher passe : sleep::swallow_touch (gui.cpp) l'avale et réveille la veille
    const bool display_was_off = leds::LEDManager::instance().is_lcd_off()
#if HAS_OD3D_UI()
        && !od3d::sleep::screen_off()
#endif
        ;
    buddy::ActivityTracker::instance().activity_ping();
    if (display_was_off) {
        return TouchscreenEvent();
    }
    // OneDrop3D (relecture du 13/12) : posé pendant le dessin d'un nouvel écran ou d'un dialogue, il visait l'ancien : jeté.
    // Seconde relecture, C4 : pas écran éteint par la veille : rien n'y est dessiné (pas de drawn()), un écran fermé pendant
    // la veille jetait tous les touchers, et plus aucun ne la réveillait (sleep::swallow_touch les avale ensuite)
#if HAS_OD3D_UI()
    const bool veille = od3d::sleep::screen_off();
#else
    constexpr bool veille = false;
#endif
    if (!veille && !od3d::gesture::screen_epoch.still(event_epoch_)) {
        return TouchscreenEvent();
    }

    return last_event_;
}

TouchscreenEvent Touchscreen_Base::get_last_event() const {
    return last_event_;
}

std::optional<point_ui16_t> Touchscreen_Base::held_point() const {
    if (gesture_recognition_state_ != GestureRecognitionState::active || last_touch_state_.multitouch_point_count != 1
        || !od3d::gesture::screen_epoch.still(gesture_epoch_)) { // audit du 22/12, n° 142 : jeté par get_event(), il n'éclaire rien
        return std::nullopt;
    }
    return last_touch_state_.multitouch_points[0].position;
}

void Touchscreen_Base::update_during_draw() {
    const uint32_t now = ticks_ms();
    if (now - draw_poll_ms_ < 10 || !is_enabled()) { // désactivé : jamais relevé, comme gui_handle_touch (pas de geste en réserve)
        return;
    }
    draw_poll_ms_ = now;
    update();
}

void Touchscreen_Base::update() {
    if (!is_hw_ok_) {
        return;
    }
    od3d::perf::touch_read(); // OneDrop3D (T169b) : le plus long écart entre deux relevés, dans OD3D_UI.CSV

    TouchState touch_state = last_touch_state_;
    touch_state.invalidate = false;
    update_impl(touch_state);

    if (touch_state.multitouch_point_count > 0) {
        metric_record_custom(&metric_touch_pos, " x=%i,y=%i", touch_state.multitouch_points[0].position.x, touch_state.multitouch_points[0].position.y);
    }

    // Gesture reported as invalid -> invalidate
    if (touch_state.invalidate) {
        gesture_recognition_state_ = GestureRecognitionState::invalid;
        od3d::perf::touch_ghost(); // OneDrop3D (T169d) : le tactile est coupé 5 s (Touchscreen_GT911::update_impl)
    }

    // Touch start -> set up gesture recognition
    else if (touch_state.multitouch_point_count == 1 && gesture_recognition_state_ == GestureRecognitionState::idle) {
        gesture_recognition_state_ = GestureRecognitionState::active;
        gesture_start_pos_ = touch_state.multitouch_points[0].position;
        gesture_start_ms_ = ticks_ms();
        gesture_epoch_ = od3d::gesture::screen_epoch.at_touch_down(); // OneDrop3D : l'écran visé
    }

    // Multiple touch points -> invalid gesture state
    else if (touch_state.multitouch_point_count > 1) {
        gesture_recognition_state_ = GestureRecognitionState::invalid;
    }

    // Touch end - recognize gesture
    else if (touch_state.multitouch_point_count == 0 && gesture_recognition_state_ != GestureRecognitionState::idle) {
        recognize_gesture();
        gesture_recognition_state_ = GestureRecognitionState::idle;
    }

    last_touch_state_ = touch_state;
}

void Touchscreen_Base::recognize_gesture() {
    if (gesture_recognition_state_ == GestureRecognitionState::invalid) {
        return;
    }

    debug_assert(last_touch_state_.multitouch_point_count > 0);
    const point_ui16_t last_touch_pos = last_touch_state_.multitouch_points[0].position;

    const point_i16_t touch_pos_diff = point_i16_t::from_point(last_touch_pos) - point_i16_t::from_point(gesture_start_pos_);

    TouchscreenEvent event {
        .pos_x = gesture_start_pos_.x,
        .pos_y = gesture_start_pos_.y,
    };

    // OneDrop3D (interface G) : balayage horizontal (retour) plus exigeant que chez Prusa : 60 px, en moins de 600 ms ;
    // toucher à 5 px près partout (T169a : LenientClickGuard n'y change plus rien). _count, rien, est déjà la valeur
    // d'un événement vide
    event.type = od3d::gesture::classify(touch_pos_diff.x, touch_pos_diff.y, ticks_ms() - gesture_start_ms_);

    metric_record_string(metric_touch_event(), "evt t%i x%i y%i", static_cast<int>(event.type), event.pos_x, event.pos_y);

    if (event) {
        event_epoch_ = gesture_epoch_; // OneDrop3D : avant de publier le geste (get_event le compare)
        last_event_ = event;
        is_last_event_consumed_ = false;
    }
}
