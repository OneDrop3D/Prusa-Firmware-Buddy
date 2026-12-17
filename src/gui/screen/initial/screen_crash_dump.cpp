/// @file
#include <gui/screen/initial/screen_crash_dump.hpp>

#include <ScreenHandler.hpp>
#include <crash_dump/crash_dump_handlers.hpp>
#include <img_resources.hpp>
#include <lang/i18n.h>
#include <window_msgbox.hpp>

bool ScreenCrashDump::should_show() {
    crash_dump::BufferT dump_buffer;
    return !crash_dump::get_present_dumps(dump_buffer).empty();
}

ScreenCrashDump::ScreenCrashDump()
    : PseudoScreenCallback {
        [] {
            crash_dump::BufferT dump_buffer;
            const auto present_dumps = crash_dump::get_present_dumps(dump_buffer);
            if (present_dumps.empty()) {
                return;
            }
            if (MsgBoxWarning(_("Crash detected. Save it to USB?"
                                "\n\nDo not share the file publicly,"
                                " the crash dump may include unencrypted sensitive information."), // OneDrop3D : plus d'envoi à Prusa, c'est notre firmware
                    Responses_YesNo)
                == Response::Yes) {
                MsgBoxIconned box { GuiDefaults::DialogFrameRect, Responses_NONE, 0, _("Saving to USB"), is_multiline::yes, &img::info_58x58 };
                box.Show();
                // Force a redraw so the box is visible during the blocking save.
                Screens::Access()->Draw();
                for (const auto &dump_handler : present_dumps) {
                    dump_handler->usb_save();
                }
                box.Hide();
                if (crash_dump::dump_is_valid() && !crash_dump::dump_is_exported()) { // OneDrop3D : sans clé, la proposition disparaissait
                    MsgBoxError(_("Error saving crash dump report to the USB drive. Please reinsert the USB drive and try again."), Responses_Ok);
                    return;
                }
            }

            for (const auto &dump_handler : present_dumps) {
                dump_handler->remove();
            }
        },
    } {}
