/// @file
#include "screen_boot_sounds_od3d.hpp"
#include "confirm_od3d.hpp"

#include "menu_od3d.hpp"
#include "widgets_od3d.hpp"

#include <display.hpp>
#include <feature/od3d/boot_image_od3d.hpp>
#include <feature/od3d/store_od3d.hpp>
#include <feature/od3d/ui_sounds_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <ScreenHandler.hpp>
#include <sound.hpp>
#include <window_msgbox.hpp>

#include <utility>

namespace od3d {

namespace {

    namespace us = ui_sounds;
    namespace bi = boot_image;

    constexpr const char *level_items[] = {
        N_("Muted"),
        N_("Low"),
        N_("Normal"),
    };
    static_assert(std::size(level_items) == size_t(us::Level::count), "un libellé par niveau");

    void store_setting(uint8_t setting) {
        od3d_store().od3d_ui_sounds.set(setting);
    }

    string_view_utf8 import_message(bi::Check c) {
        switch (c) {
        case bi::Check::ok:
            return _("Startup image imported. It appears at the next start; check it now with View.");
        case bi::Check::missing:
            return _("No OD3D_IMG.QOI at the root of the USB drive. Make it on the computer with image-demarrage.html.");
        case bi::Check::too_big:
            return _("Image too large (640 kB at most). image-demarrage.html makes a smaller file.");
        case bi::Check::not_qoi:
            return _("This file is not a QOI image. Make it with image-demarrage.html.");
        case bi::Check::wrong_size:
            return _("The image must be 480 x 320 pixels. Make it with image-demarrage.html.");
        case bi::Check::corrupt:
            return _("The image file is damaged. Copy it again to the USB drive.");
        case bi::Check::no_space:
            return _("Not enough room in the printer memory for this image.");
        case bi::Check::write_failed:
            break;
        }
        return _("Writing to the printer memory failed. The previous image is kept.");
    }

} // namespace

MI_UI_SOUNDS::MI_UI_SOUNDS()
    : MenuItemSwitch(_("Interface sounds\nStartup, buttons, alerts, print end"), level_items, size_t(us::level(od3d_store().od3d_ui_sounds.get()))) {
    SetIconId(&img::music_16x16);
}

bool MI_UI_SOUNDS::on_item_selected(const OnItemSelectedArgs &args) {
    store_setting(us::with_level(od3d_store().od3d_ui_sounds.get(), us::Level(args.new_index)));
    us::play(us::Cue::confirm); // le niveau choisi se fait entendre (rien si « Coupés » ou en mode Silencieux)
    return MenuItemSwitch::on_item_selected(args);
}

MI_TOUCH_CLICK::MI_TOUCH_CLICK()
    : WI_ICON_SWITCH_OFF_ON_t(us::click(od3d_store().od3d_ui_sounds.get()), _("Click on touch\nLight tick at each tap"), &img::settings_16x16) {}

void MI_TOUCH_CLICK::OnChange(size_t) {
    store_setting(us::with_click(od3d_store().od3d_ui_sounds.get(), value()));
    us::play(us::Cue::tap);
}

void MI_TOUCH_CLICK::Loop() {
    enable_or_say(*this, us::level(od3d_store().od3d_ui_sounds.get()) != us::Level::off, turn_on_above);
}

// Ce que fait chaque mode, d'après sound.cpp : en Silencieux, seules les erreurs graves sonnent encore (critical_alert,
// forcé) ; Une fois : chaque bip une fois ; Fort : les appels (waiting_beep) reviennent toutes les 2 s jusqu'à la réponse ;
// Aider (« Assist ») : comme Fort, plus un tic à chaque cran de la molette (encoder_move) et en bout de liste
MI_NOTE_SOUND_MODE::MI_NOTE_SOUND_MODE()
    : MI_SECTION_BASE([] {
        switch (sound::get_mode()) {
        case SoundMode::silent:
            return _("No beeps, except for serious errors.");
        case SoundMode::once:
            return _("Each alert sounds only once.");
        case SoundMode::assist:
            return _("Like Loud, plus a tick at each knob step.");
        default:
            return _("Alerts sound until you respond.");
        }
    }(),
        Kind::note) {}

namespace {

    string_view_utf8 listen_label(us::Cue cue) {
        switch (cue) {
        case us::Cue::boot:
            return _("Startup");
        case us::Cue::confirm:
            return _("Confirm\nMain button touched");
        case us::Cue::back:
            return _("Back\nReturn or cancel");
        case us::Cue::error:
            return _("Error\nA calibration or import failed");
        case us::Cue::alert:
            return _("Alert\nWarning before printing");
        case us::Cue::print_done:
            return _("Print finished");
        case us::Cue::calib_done:
        case us::Cue::tap:
        case us::Cue::count:
            break;
        }
        return _("Calibration passed");
    }

} // namespace

MI_LISTEN_BASE::MI_LISTEN_BASE(us::Cue cue)
    : IWindowMenuItem(listen_label(cue), &img::music_16x16, is_enabled_t::yes, is_hidden_t::no)
    , cue(cue) {}

void MI_LISTEN_BASE::click(IWindowMenu &) {
    us::preview(cue);
}

MI_BOOT_IMAGE_IMPORT::MI_BOOT_IMAGE_IMPORT()
    : IWindowMenuItem(_("Import from USB drive"), &img::folder_full_16x16, is_enabled_t::yes, is_hidden_t::no) {}

void MI_BOOT_IMAGE_IMPORT::click(IWindowMenu &) {
    if (!confirm(_("Import the startup image?\nOD3D_IMG.QOI takes a few seconds; the screen does not move meanwhile."), style::Tone::neutral, ui::tr(N_("Import")), ui::tr(N_("Not now")))) {
        return;
    }
    const bi::Check c = bi::import_from_usb(); // tâche de l'interface, quelques secondes (comme une capture d'écran)
    if (c == bi::Check::ok) {
        MsgBoxInfo(import_message(c), Responses_Ok);
    } else {
        us::play(us::Cue::error);
        MsgBoxWarning(import_message(c), Responses_Ok);
    }
}

void MI_BOOT_IMAGE_IMPORT::Loop() {
    lock_while_printing(*this);
}

MI_BOOT_IMAGE_PREVIEW::MI_BOOT_IMAGE_PREVIEW()
    : IWindowMenuItem(_("View\nTouch or press the knob to come back"), &img::info_16x16, is_enabled_t::yes, is_hidden_t::no) {}

void MI_BOOT_IMAGE_PREVIEW::click(IWindowMenu &) {
    if (!bi::present()) {
        MsgBoxInfo(_("No custom startup image: the printer shows the theme image, or the Prusa screen with the Classic theme."), Responses_Ok);
        return;
    }
    open_screen<ScreenBootImagePreview>();
}

MI_BOOT_IMAGE_RESET::MI_BOOT_IMAGE_RESET()
    : IWindowMenuItem(_("Original image\nRemove the custom image"), &img::cancel_16x16, is_enabled_t::yes, is_hidden_t::no) {}

void MI_BOOT_IMAGE_RESET::click(IWindowMenu &) {
    if (!bi::present()) {
        MsgBoxInfo(_("No custom startup image: the printer shows the theme image, or the Prusa screen with the Classic theme."), Responses_Ok);
        return;
    }
    if (!confirm(_("Remove your startup image?\nThe theme image comes back, or the Prusa screen with the Classic theme."), style::Tone::danger, ui::tr(N_("Remove the image")), ui::tr(N_("Keep the image")))) {
        return;
    }
    if (!bi::remove()) {
        us::play(us::Cue::error);
        MsgBoxWarning(_("Could not remove the startup image."), Responses_Ok);
        return;
    }
    MsgBoxInfo(_("Custom startup image removed."), Responses_Ok);
}

void MI_BOOT_IMAGE_RESET::Loop() {
    lock_while_printing(*this);
}

ScreenBootImagePreview::ScreenBootImagePreview()
    : screen_t() {}

void ScreenBootImagePreview::unconditionalDraw() {
    if (!bi::draw()) {
        display::fill_rect(GetRect(), COLOR_BLACK); // style: image plein écran (sans image : le noir)
    }
}

void ScreenBootImagePreview::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::CLICK:
    case GUI_event_t::TOUCH_CLICK:
        if (!std::exchange(closing, true)) {
            Screens::Access()->close_screen();
        }
        break;
    default:
        screen_t::windowEvent(sender, event, param);
        break;
    }
}

} // namespace od3d
