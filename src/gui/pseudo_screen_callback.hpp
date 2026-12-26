#pragma once

#include "gui.hpp"
#include "screen.hpp"
#include "window_header.hpp"

#include <option/has_od3d_ui.h>
#if HAS_OD3D_UI()
    #include <gui/od3d/screen_home_od3d.hpp>
#endif

/// A "pseudo" screen - the only thing it does is calling the callback and then closing itself
#if HAS_OD3D_UI()
class PseudoScreenCallback : public od3d::ScreenHome { // OneDrop3D: its question opens over the home page, not over an empty screen
#else
class PseudoScreenCallback : public screen_t {
#endif
public:
    using Callback = void (*)();

public:
    PseudoScreenCallback(Callback callback);

protected:
    virtual void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

#if !HAS_OD3D_UI()
private:
    // Header must remain here, screen without a window does not support dialogs
    // and I use internally message box
    // it is known bug, but i am not about to fix it
    // because is a really edge case and it would complicate code a lot
    window_header_t header;
#endif

private:
    const Callback callback;

    bool callback_called = false;
};
