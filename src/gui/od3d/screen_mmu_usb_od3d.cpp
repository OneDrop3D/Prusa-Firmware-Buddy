/// @file
#include "screen_mmu_usb_od3d.hpp"
#include "confirm_od3d.hpp"
#include "menu_od3d.hpp"
#include "atelier_od3d.hpp" // try_gcode
#include "page_mmu_speed_od3d.hpp" // measure::note_columns

#include <common/marlin_vars.hpp>
#include <config_store/store_instance.hpp>
#include <cstdarg>
#include <cstdio>
#include <feature/od3d/calib_assistant_od3d.hpp>
#include <feature/od3d/mmu_flash_od3d.hpp>
#include <feature/od3d/mmu_usb_od3d.hpp>
#include <feature/prusa/MMU2/mmu2_mk4.h>
#include <feature/prusa/MMU2/mmu2_state.h>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <ScreenHandler.hpp>
#include <timing.h>
#include <usb_host.h>
#include <window_msgbox.hpp>

namespace od3d {

namespace {

    using Tag = MmuUsbModel::Tag;
    constexpr uint32_t pending_timeout_ms = 3'000; ///< file des G-codes pleine ou commande refusée : on cesse d'attendre
    constexpr uint32_t restart_timeout_ms = 30'000; ///< après « Terminer », le MMU n'est pas revenu

    /// M709 S2 si le mode n'est pas déjà actif ; faux s'il est refusé
    bool enter_usb_mode() {
        if (mmu_usb::active()) {
            return true;
        }
        if (marlin_client::is_printing()) {
            MsgBoxWarning(_("Not while printing."), Responses_Ok);
            return false;
        }
        // MMU-3 : derrière un G-code (test du MMU, mesure), M709 S2 attendrait sa fin puis partirait seul, l'écran ayant
        // cessé d'attendre (pending_timeout_ms). Comme printer_free() de l'écran du tube ; entre deux tests d'une série, oui
        if (marlin_vars().is_processing.get()) {
            MsgBoxWarning(_("Printer is busy. Please try repeating the action later."), Responses_Ok);
            return false;
        }
        if (calib_assistant::mmu_in_use()) { // la série reprend le MMU ensuite : les autres tests peuvent tourner pendant le flash
            MsgBoxWarning(_("The calibration assistant is using the MMU. Try again after this test."), Responses_Ok);
            return false;
        }
        if (!config_store().mmu2_enabled.get()) {
            MsgBoxWarning(_("Turn the MMU on first (MMU settings)."), Responses_Ok);
            return false;
        }
        return try_gcode("M709 S2");
    }

    /// Écriture du firmware du MMU en cours : rien ne l'interrompt. Pas mmu_flash::busy(), vrai aussi en attente
    bool writing() {
        const auto phase = mmu_flash::status().phase;
        return phase == mmu_flash::Phase::connecting || phase == mmu_flash::Phase::writing;
    }

    using Text = std::array<char, 160>; ///< 122 octets pour le plus long message, en français

    void put(Text &text, const string_view_utf8 &label) {
        label.copyToRAM(text);
    }

    /// `label` traduit, puis la valeur
    __attribute__((format(printf, 3, 4))) void compose(Text &text, const string_view_utf8 &label, const char *format, ...) {
        char prefix[64];
        label.copyToRAM(prefix, sizeof(prefix));
        char value[24];
        va_list args;
        va_start(args, format);
        vsnprintf(value, sizeof(value), format, args);
        va_end(args);
        snprintf(text.data(), text.size(), "%s %s", prefix, value);
    }

} // namespace

bool fsensor_calibration_allowed() {
    if (mmu_usb::active()) {
        MsgBoxWarning(_("MMU USB update in progress: this test would cut the MMU power. Finish the update first."), Responses_Ok);
        return false;
    }
    return true;
}

MI_MMU_USB::MI_MMU_USB()
    : IWindowMenuItem(_("Update the MMU from a computer\nThe printer stops talking to it"), &img::spool_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_MMU_USB::click(IWindowMenu &) {
    if (enter_usb_mode()) {
        ScreenMmuUsb::open_front = writing(); // FLASH-2 : écriture par le port avant en cours : son écran, son avancement
        open_screen<ScreenMmuUsb>();
    }
}

MI_MMU_USB_FRONT::MI_MMU_USB_FRONT()
    : IWindowMenuItem(_("Update the MMU via the front USB\nMMU micro-USB into the front port"), &img::spool_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_MMU_USB_FRONT::click(IWindowMenu &) {
    if (enter_usb_mode()) {
        ScreenMmuUsb::open_front = true;
        open_screen<ScreenMmuUsb>();
    }
}

ScreenMmuUsb::ScreenMmuUsb()
    : ScreenMmuUsb(std::make_index_sequence<MmuUsbModel::tag_count>()) {}

template <size_t... I>
ScreenMmuUsb::ScreenMmuUsb(std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<MmuUsbModel, draw_mmu_usb>, &model, &model.chrome, style::page_area)
    , front(open_front)
    , header(this, front ? _("MMU via front USB") : _("MMU USB update"), true)
    , zones { ui::Zone(this, mmu_usb_page::button(I, front), I)... }
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant l'installation
    if (front) {
        model.info = ui::tr(N_("The printer holds the MMU firmware: no computer needed. It writes it, then checks it."));
        model.steps[0].text = ui::tr(N_("Remove the USB drive from the printer"));
        model.steps[1].text = ui::tr(N_("Plug the MMU micro-USB into the front port"));
        model.steps[2].text = ui::tr(N_("Tap Install, wait until it is verified"));
        model.steps[3].text = ui::tr(N_("Unplug the cable, then tap Finish"));
        model.step_count = 4;
    } else {
        model.info = ui::tr(N_("The MMU stays powered, but the printer no longer talks to it."));
        model.steps[0].text = ui::tr(N_("Plug the MMU micro-USB into the computer"));
        model.steps[1].text = ui::tr(N_("Install with PrintForge or PrusaSlicer"));
        model.steps[2].text = ui::tr(N_("Come back here and tap Finish"));
        model.step_count = 3;
    }
    model.enabled.fill(true);
    if (mmu_flash::Version v; front && mmu_flash::bundled(v)) {
        snprintf(version_text.data(), version_text.size(), "%u.%u.%u+%u", v.major, v.minor, v.patch, v.build);
    }
    model.install = front;
    if (!front) {
        zones[Tag::tag_install].Hide();
    }
    if (!mmu_usb::active()) {
        pending = Pending::start; // ouvert par MI_MMU_USB, qui vient d'envoyer M709 S2
        pending_ms = ticks_ms();
    }
    update();
    first_zone().SetFocus();
}

ui::Zone &ScreenMmuUsb::first_zone() {
    return zones[front && zones[Tag::tag_install].IsEnabled() ? Tag::tag_install : Tag::tag_action];
}

void ScreenMmuUsb::enable(uint8_t tag, bool on, const char *reason) {
    model.enabled[tag] = on;
    zones[tag].enable(on, reason); // repeinte si elle change ; inactive, elle passe le focus
}

void ScreenMmuUsb::show_steps() {
    using Mark = ui::StepSpec::Mark;
    const auto phase = mmu_flash::status().phase;
    const bool verified = front && phase == mmu_flash::Phase::done;
    const bool over = finished && (!front || verified); // « Terminer », pas « Annuler » : le MMU redémarre
    // Par l'ordinateur, rien ne se voit d'ici : les gestes restent à faire jusqu'à « Terminer »
    const bool drive_out = verified || writing() || !usb_host::is_media_inserted();
    const bool plugged = verified || writing() || mmu_flash::device() != mmu_flash::Device::none;
    const std::array<bool, 4> done { over || (front && drive_out), over || (front && plugged), over || verified, over };
    bool changed = verified != model.verified;
    model.verified = verified;
    bool next = front;
    for (uint8_t i = 0; i < model.step_count; ++i) {
        const Mark mark = done[i] ? Mark::done : !next ? Mark::todo
            : i == 2 && phase == mmu_flash::Phase::failed ? Mark::failed
                                                          : Mark::current;
        next = next && done[i];
        changed |= mark != model.steps[i].mark;
        model.steps[i].mark = mark;
    }
    if (changed) {
        mark(mmu_usb_page::steps);
        mark(style::with_ring(mmu_usb_page::button(Tag::tag_action, front)));
    }
}

void ScreenMmuUsb::front_state(Text &text, bool busy) {
    using mmu_flash::Error;
    using mmu_flash::Phase;
    const auto st = mmu_flash::status();

    const bool show_bar = busy || st.phase == Phase::done;
    if (show_bar != model.bar || st.percent != model.percent) {
        model.bar = show_bar;
        model.percent = st.percent;
        mark(mmu_usb_page::bar);
    }

    const bool retry = st.phase == Phase::failed;
    if (retry != model.retry) {
        model.retry = retry;
        mark(style::with_ring(mmu_usb_page::button(Tag::tag_install, front)));
    }
    // Sans MMU vu aussi : mode de secours, l'écriture attend que l'on appuie sur son bouton reset
    enable(Tag::tag_install, !busy && st.phase != Phase::done && !usb_host::is_media_inserted() && version_text[0], busy ? ui::why::busy : usb_host::is_media_inserted() ? ui::why::remove_usb
                                                                                                                                                                         : ui::why::other);

    switch (st.phase) {
    case Phase::connecting:
        return put(text, mmu_flash::device() == mmu_flash::Device::none ? _("Press the MMU reset button, next to its USB.") : _("Starting the MMU bootloader..."));
    case Phase::writing:
        return compose(text, _("Writing and reading back:"), "%u %%", unsigned(st.percent));
    case Phase::done:
        return put(text, _("Verified. Unplug the cable, then Finish."));
    case Phase::failed:
        switch (st.error) {
        case Error::file:
            return put(text, _("MMU firmware missing in the printer. Update it from a computer instead."));
        case Error::no_mmu:
            return put(text, _("MMU cable unplugged. Plug it back in, then Retry."));
        case Error::not_seen:
            return put(text, _("No MMU seen: check the data cable, then Retry."));
        case Error::no_bootloader:
            return put(text, _("The MMU did not enter its bootloader. Press its reset button, then Retry."));
        case Error::no_answer:
            if (st.command == 'S') {
                // Pas de réponse au premier échange : la lettre seule (« : S ») ne disait rien (photo du 24/11)
                return put(text, _("The MMU bootloader did not answer. Unplug and replug its micro-USB, press its reset button, then Retry."));
            }
            return put(text, _("The MMU did not answer the bootloader. Unplug and replug its micro-USB, then Retry."));
        case Error::refused:
            return put(text, _("The MMU refused the bootloader command. Retry."));
        case Error::wrong_chip:
            return put(text, _("Not an MMU3 board: nothing written. Check which cable is plugged in."));
        case Error::verify:
            return compose(text, _("Check failed, tap Retry. Address:"), "0x%04X", unsigned(st.address));
        case Error::none:
            break;
        }
        return;
    case Phase::idle:
        break;
    }
    if (!version_text[0]) {
        put(text, _("MMU firmware missing in the printer. Update it from a computer instead."));
    } else if (usb_host::is_media_inserted()) {
        put(text, _("Remove the USB drive from the front port."));
    } else if (mmu_flash::device() != mmu_flash::Device::none) {
        compose(text, _("MMU connected, firmware to install:"), "%s", version_text.data());
    } else {
        put(text, _("MMU not seen? Tap Install, then its reset button."));
    }
}

void ScreenMmuUsb::update() {
    const bool on = mmu_usb::active();
    const auto mmu = MMU2::xState(marlin_vars().mmu2_state.get());
    if (pending == Pending::finish && !on) {
        finished = true; // M709 X2 exécutée : seule la fin du cycle autorise « Installed: »
    }
    if (pending != Pending::none && ((pending == Pending::start) == on || ticks_diff(ticks_ms(), pending_ms) > int32_t(pending_timeout_ms))) {
        pending = Pending::none;
    }

    show_steps();
    const bool waiting = pending == Pending::start || (on && pending != Pending::finish);
    const bool busy = writing(); // FLASH-2 : même si l'écran n'est pas celui du port avant, « Terminer » couperait le MMU
    Text text {};
    style::Tone tone = style::Tone::neutral;
    if (front && on && pending == Pending::none) {
        front_state(text, busy);
        const auto phase = mmu_flash::status().phase;
        tone = phase == mmu_flash::Phase::failed ? style::Tone::danger : phase == mmu_flash::Phase::done ? style::Tone::ok
                                                                                                     : style::Tone::neutral;
    } else if (pending == Pending::start) {
        put(text, _("Stopping the communication..."));
    } else if (waiting) {
        put(text, _("The MMU waits for the computer."));
    } else if (mmu == MMU2::xState::Active && finished) {
        // Après « Terminer » : la version relue par la poignée de main, build compris
        const auto v = MMU2::mmu2.GetMMUFWVersion();
        char prefix[32];
        _("Installed:").copyToRAM(prefix, sizeof(prefix));
        snprintf(text.data(), text.size(), "%s MMU %d.%d.%d+%u", prefix, v.major, v.minor, v.build, unsigned(MMU2::mmu2.GetMMUFWVersionBuild()));
        tone = style::Tone::ok;
    } else if (!config_store().mmu2_enabled.get()) {
        put(text, _("Enable the MMU in MMU settings."));
    } else if (finished && mmu != MMU2::xState::Active && ticks_diff(ticks_ms(), pending_ms) > int32_t(restart_timeout_ms)) {
        // Resté dans son chargeur après une écriture ratée : il ne reviendra pas seul (audit du 22/12, n° 90)
        put(text, _("The MMU does not respond. Close, then do the installation again."));
        tone = style::Tone::danger;
    } else {
        put(text, _("Restarting the MMU..."));
    }
    if (front && !(on && pending == Pending::none)) {
        if (model.bar) {
            model.bar = false;
            mark(mmu_usb_page::bar);
        }
        enable(Tag::tag_install, false, ui::why::busy);
    }
    text::wrap(text.data(), measure::note_columns);
    if (text != model.state || tone != model.tone || !shown) { // le texte ne change que quelques fois : pas de dessin à chaque tour
        model.state = text;
        model.tone = tone;
        mark(layout::note(MmuUsbModel::note_lines));
    }

    if (waiting != model.waiting || !shown) {
        model.waiting = waiting;
        mark(style::with_ring(mmu_usb_page::button(Tag::tag_action, front)));
    }
    shown = true;
    const bool action_on = pending == Pending::none && !busy;
    const bool lit = action_on && !zones[Tag::tag_action].IsEnabled();
    enable(Tag::tag_action, action_on, ui::why::busy);
    // NAV-1, NAV-15 : « Terminer » qui se rallume (écran ouvert avant l'arrêt du MMU, écriture finie) reprend la molette
    // partie sur l'en-tête ou un onglet ; sur « Installer », elle y reste. Par le port avant, « Installer » d'abord, pas « Annuler »
    if (lit && !GetFirstDialog() && !has_zone(get_focused_child_window())) {
        first_zone().SetFocus();
    }
}

void ScreenMmuUsb::install() {
    if (marlin_client::is_printing()) {
        MsgBoxWarning(_("Not while printing."), Responses_Ok);
        return;
    }
    StringViewUtf8Parameters<16> params;
    if (confirm(_("Write MMU firmware %s from the printer? Do not unplug anything until it is verified.").formatted(params, version_text.data()), style::Tone::warning, ui::tr(N_("Install")), ui::tr(N_("Not now")))) {
        mmu_flash::start();
    }
}

void ScreenMmuUsb::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::CHILD_CLICK: {
        const uint8_t tag = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        if (tag == Tag::tag_install) {
            install();
        } else if (tag == Tag::tag_action) {
            if (mmu_usb::active()) {
                // Coupure de l'alimentation, puis reprise du protocole : le MMU démarre sur son nouveau firmware
                if (try_gcode("M709 X2")) {
                    pending = Pending::finish;
                    pending_ms = ticks_ms();
                }
            } else {
                Screens::Access()->close_screen();
                return;
            }
        }
        update();
        return;
    }

    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

} // namespace od3d
