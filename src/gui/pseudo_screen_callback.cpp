#include "pseudo_screen_callback.hpp"

#include "ScreenHandler.hpp"
#include <hw/touchscreen/touchscreen.hpp>

PseudoScreenCallback::PseudoScreenCallback(Callback callback)
#if HAS_OD3D_UI()
    : callback(callback) {}
#else
    : screen_t()
    , header(this, {})
    , callback(callback) {
}
#endif

    void PseudoScreenCallback::windowEvent([[maybe_unused]] window_t * sender, [[maybe_unused]] GUI_event_t event, [[maybe_unused]] void *param) {
    if (callback_called) {
        return;
    }
#if HAS_OD3D_UI()
    if (event != GUI_event_t::LOOP || IsInvalid()) {
        return; // OneDrop3D: the home page first
    }
#endif

    callback_called = true;
    callback();
    close_screen();
}
