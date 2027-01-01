/// @file
#include "screen_update_od3d.hpp"
#include "accelerometer_guide_od3d.hpp"
#include "confirm_od3d.hpp"

#include "menu_items_od3d.hpp"
#include "menu_od3d.hpp" // section_tab
#include "spinner_od3d.hpp"
#include "why_od3d.hpp"

#include <i18n.h>
#include <img_resources.hpp>
#include <feature/od3d/update_math_od3d.hpp>
#include <timing.h>
#include <version/version.hpp>

#include <cstdio>
#include <cstring>

namespace od3d {

using update::State;

void own_version(std::span<char> out) {
    const unsigned n = update::release_of(version::project_version_full);
    snprintf(out.data(), out.size(), n ? "%d.%d.%d.%u" : "%d.%d.%d", int(version::project_version_major), int(version::project_version_minor), int(version::project_version_patch), n);
}

// Ce qu'il y a à savoir sans ouvrir : la version à installer, sinon la sienne
MI_UPDATE::MI_UPDATE()
    : IWindowMenuItem({}, &img::refresh_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {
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

namespace {
    using Tag = UpdateModel::Tag;
    using Action = UpdateModel::Action;
    using Mark = ui::StepSpec::Mark;

    /// Où en est la recherche : la 2e ligne de ces textes (la 1re est sur le bouton ou dans l'anneau)
    void state_text(std::span<char> out, const update::Status &s) {
        StringViewUtf8Parameters<24> params;
        string_view_utf8 label;
        switch (s.state) {
        case State::none:
            label = _("Installed version");
            break;
        case State::checking:
            label = _("Check now\nChecking...");
            break;
        case State::up_to_date:
            label = _("Up to date");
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
            label = _("Version %s\nWaits for a free printer").formatted(params, s.version.data());
            break;
        case State::manual:
            label = _("Install version %s\nOnly if you choose to").formatted(params, s.version.data());
            break;
        case State::no_usb:
            label = _("Version %s\nInsert a USB drive").formatted(params, s.version.data());
            break;
        case State::downloading:
            label = _("Version %s\nDownloading: %d %%").formatted(params, s.version.data(), int(s.percent));
            break;
        case State::ready:
            label = _("Install version %s\nWaits for an idle, cold printer").formatted(params, s.version.data());
            break;
        }
        std::array<char, 112> text;
        label.copyToRAM(text);
        const char *const line = strchr(text.data(), '\n');
        strlcpy(out.data(), line ? line + 1 : text.data(), out.size());
    }

    /// Chercher, télécharger, installer
    constexpr std::array<Mark, 3> steps_of(State s) {
        switch (s) {
        case State::none:
            return { Mark::todo, Mark::todo, Mark::todo };
        case State::checking:
            return { Mark::current, Mark::todo, Mark::todo };
        case State::up_to_date:
            return { Mark::done, Mark::todo, Mark::todo };
        case State::offline:
        case State::refused:
            return { Mark::failed, Mark::todo, Mark::todo };
        case State::failed:
        case State::usb_error:
            return { Mark::done, Mark::failed, Mark::todo };
        case State::ready:
            return { Mark::done, Mark::done, Mark::current };
        default:
            return { Mark::done, Mark::current, Mark::todo };
        }
    }
} // namespace

ScreenUpdate::ScreenUpdate()
    : ScreenUpdate(std::make_index_sequence<UpdateModel::tag_count>()) {}

template <size_t... I>
ScreenUpdate::ScreenUpdate(std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<UpdateModel, draw_update>, &model, &model.chrome, style::page_area)
    , header(this, _("Update"), true)
    , zones { ui::Zone(this, I == Tag::tag_action ? update_page::action : update_page::row(I - Tag::tag_automatic), I)... }
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // on suit le téléchargement et l'installation, puis on quitte soi-même (01/01)
    model.automatic = update::automatic();
    model.beta = update::beta();
    show();
    zones[Tag::tag_action].SetFocus();
}

void ScreenUpdate::show() {
    const update::Status s = update::status();
    if (model.percent < 0) {
        if (const uint16_t turned = uint16_t(spinner::step_at(ticks_ms()) * 360 / spinner::steps); turned != model.turned) {
            model.turned = turned;
            mark(update_page::ring);
        }
    }
    if (shown == s) {
        return;
    }
    shown = s;
    const bool found = to_install(s.state) || s.state == State::downloading;
    if (found) {
        model.version = s.version;
    } else {
        own_version(model.version);
    }
    state_text(model.state, s);
    model.steps = steps_of(s.state);
    const bool wrong = s.state == State::failed || s.state == State::refused || s.state == State::usb_error;
    model.tone = wrong ? style::Tone::danger : s.state == State::offline ? style::Tone::warning
        : s.state == State::up_to_date                                   ? style::Tone::ok
                                                                         : style::Tone::accent;
    model.percent = s.state == State::checking ? -1 : s.state == State::downloading                     ? int8_t(s.percent)
        : wrong || s.state == State::offline || s.state == State::up_to_date || s.state == State::ready ? 100
                                                                                                        : 0;
    model.action = s.asked && (s.state == State::found || s.state == State::no_usb || s.state == State::ready) ? Action::cancel
        : s.state == State::ready || s.state == State::manual                                                  ? Action::install
                                                                                                               : Action::check;
    model.can_act = s.state != State::checking && s.state != State::downloading;
    zones[Tag::tag_action].enable(model.can_act, ui::why::busy);
    mark(update_page::card);
    mark(update_page::progress);
}

void ScreenUpdate::act() {
    switch (model.action) {
    case Action::cancel: // demandée : un toucher y renonce (audit du 22/12, n° 160)
        update::forget_install();
        show_notice(_("Installation\ncancelled"));
        break;
    case Action::check:
        update::look();
        break;
    case Action::install:
        if (confirm(N_("Install the update?\nThe printer restarts as soon as it is cold."), style::Tone::warning, N_("Install"), N_("Not now")) && accelerometer_off_nozzle()) {
            update::install_now();
        }
        break;
    }
}

void ScreenUpdate::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        show();
        break;

    case GUI_event_t::CHILD_CLICK: {
        const uint8_t tag = uint8_t(reinterpret_cast<uintptr_t>(param));
        if (tag == Tag::tag_action) {
            act();
        } else if (tag == Tag::tag_automatic) {
            update::set_automatic(model.automatic = !model.automatic);
        } else if (tag == Tag::tag_beta) {
            update::set_beta(model.beta = !model.beta);
        }
        if (tag != Tag::tag_action && tag < Tag::tag_count) {
            mark(update_page::row(tag - Tag::tag_automatic));
        }
        return;
    }

    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

} // namespace od3d
