/// @file
#include "screen_update_od3d.hpp"
#include "accelerometer_guide_od3d.hpp"
#include "confirm_od3d.hpp"

#include "menu_items_od3d.hpp"
#include "widgets_od3d.hpp"

#include <i18n.h>
#include <img_resources.hpp>
#include <feature/od3d/update_math_od3d.hpp>
#include <version/version.hpp>

#include <cstdio>

namespace od3d {

using update::State;

void own_version(std::span<char> out) {
    const unsigned n = update::release_of(version::project_version_full);
    snprintf(out.data(), out.size(), n ? "%d.%d.%d.%u" : "%d.%d.%d", int(version::project_version_major), int(version::project_version_minor), int(version::project_version_patch), n);
}

// Ce qu'il y a à savoir sans ouvrir : la version à installer, sinon la sienne
MI_UPDATE::MI_UPDATE()
    : IWindowMenuItem({}, &img::cycle_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {
    const update::Status s = update::status();
    std::array<char, 16> version;
    own_version(version);
    StringViewUtf8Parameters<16> params;
    const bool found = to_install(s.state);
    (found ? _("Update\nVersion %s to install") : s.state == State::up_to_date ? _("Update\nUp to date: version %s")
                                                                               : _("Update\nInstalled: version %s"))
        .formatted(params, found ? s.version.data() : version.data())
        .copyToRAM(text);
    SetLabel(string_view_utf8::MakeRAM(text.data()));
}

void MI_UPDATE::click(IWindowMenu &) {
    open_screen<ScreenUpdate>();
}

MI_UPDATE_AUTO::MI_UPDATE_AUTO()
    : WI_ICON_SWITCH_OFF_ON_t(update::automatic(), _("Automatic updates\nInstalled when idle and cold"), &img::cycle_16x16) {}

void MI_UPDATE_AUTO::OnChange(size_t) {
    update::set_automatic(value());
}

MI_UPDATE_BETA::MI_UPDATE_BETA()
    : WI_ICON_SWITCH_OFF_ON_t(update::beta(), _("Beta versions\nNewer, less tested"), &img::warning_16x16) {}

void MI_UPDATE_BETA::OnChange(size_t) {
    update::set_beta(value());
}

MI_UPDATE_NOW::MI_UPDATE_NOW()
    : IWindowMenuItem(_("Check now"), &img::lan_16x16, is_enabled_t::yes, is_hidden_t::no) {
    Loop();
}

void MI_UPDATE_NOW::Loop() {
    const update::Status s = update::status();
    if (shown == s) {
        return;
    }
    shown = s;
    StringViewUtf8Parameters<24> params;
    string_view_utf8 label;
    std::array<char, 16> own;
    own_version(own);
    switch (s.state) {
    case State::none:
        label = _("Check now\nInstalled: version %s").formatted(params, own.data());
        break;
    case State::checking:
        label = _("Check now\nChecking...");
        break;
    case State::up_to_date:
        label = _("Check now\nUp to date: version %s").formatted(params, own.data());
        break;
    case State::offline:
        label = _("Check now\nNo answer from the server");
        break;
    case State::failed:
        label = _("Check now\nThe last update failed");
        break;
    case State::refused: // REGL-23 : rien n'a été tenté
        label = _("Check now\nServer answer refused");
        break;
    case State::usb_error:
        label = _("Check now\nCannot write to the USB drive");
        break;
    case State::found:
        label = (s.asked ? _("Version %s\nWaits for a free printer; tap: cancel") : _("Version %s\nWaits for a free printer")).formatted(params, s.version.data());
        break;
    case State::manual:
        label = _("Install version %s\nOnly if you choose to").formatted(params, s.version.data());
        break;
    case State::no_usb:
        label = (s.asked ? _("Version %s\nInsert a USB drive; tap: cancel") : _("Version %s\nInsert a USB drive")).formatted(params, s.version.data());
        break;
    case State::downloading:
        label = _("Version %s\nDownloading: %d %%").formatted(params, s.version.data(), int(s.percent));
        break;
    case State::ready:
        // Demandée : un toucher y renonce (audit du 22/12, n° 160)
        label = (s.asked ? _("Version %s\nWaits until it is cold; tap: cancel") : _("Install version %s\nWaits for an idle, cold printer")).formatted(params, s.version.data());
        break;
    }
    label.copyToRAM(text);
    SetLabel(string_view_utf8::MakeRAM(text.data()));
    InValidateLabel(); // SetLabel ne voit pas un même tampon réécrit : « Recherche... » restait à l'écran
}

void MI_UPDATE_NOW::click(IWindowMenu &) {
    const update::Status now = update::status();
    const State state = now.state;
    if (state == State::checking || state == State::downloading) {
        return; // l'étiquette dit déjà qu'une recherche ou un téléchargement est en cours
    }
    if (now.asked && (state == State::found || state == State::no_usb || state == State::ready)) {
        update::forget_install();
        show_notice(_("Installation\ncancelled"));
        return;
    }
    if (state != State::ready && state != State::manual) {
        update::look();
    } else if (confirm(_("Install the update?\nThe printer restarts as soon as it is cold."), style::Tone::warning, ui::tr(N_("Install")), ui::tr(N_("Not now"))) && accelerometer_off_nozzle()) {
        update::install_now();
    }
}

ScreenUpdate::ScreenUpdate()
    : BasicScreenMenu(_("Update")) {}

} // namespace od3d
