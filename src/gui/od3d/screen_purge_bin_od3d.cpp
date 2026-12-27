/// @file
#include "screen_purge_bin_od3d.hpp"

#include "accelerometer_guide_od3d.hpp" // may_start_measure
#include "atelier_od3d.hpp" // try_gcode

#include <cmath>
#include <feature/od3d/purge_bin_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>

namespace od3d {

namespace {

    using purge_bin::Saved;

    constexpr NumericInputConfig x_config = {
        .min_value = purge_bin::x_min,
        .max_value = purge_bin::x_max,
        .step = 5,
        .unit = Unit::millimeter,
    };
    constexpr NumericInputConfig retract_config = {
        .min_value = purge_bin::retract_min / 10.f,
        .max_value = purge_bin::retract_max / 10.f,
        .step = 0.1f,
        .max_decimal_places = 1,
        .unit = Unit::millimeter,
    };

    template <typename F>
    void modify(F &&f) {
        Saved s = purge_bin::settings();
        f(s);
        purge_bin::set_settings(s);
    }

} // namespace

MI_PURGE_BIN::MI_PURGE_BIN()
    : MenuLink(N_("Purge bin\nIn front of the bed"), &img::spool_16x16) {}

void MI_PURGE_BIN::click(IWindowMenu &) {
    open_screen<ScreenPurgeBin>();
}

MI_PURGE_BIN_ON::MI_PURGE_BIN_ON()
    : WI_ICON_SWITCH_OFF_ON_t(purge_bin::settings().on, _("Bin in place\nPurges fall into it"), &img::spool_16x16) {}

void MI_PURGE_BIN_ON::OnChange(size_t) {
    modify([this](Saved &s) { s.on = value(); });
}

MI_PURGE_BIN_X::MI_PURGE_BIN_X()
    : WiSpin(purge_bin::settings().x, x_config, _("Where it falls (X)\nLeft of the brush"), &img::width_16x16) {}

void MI_PURGE_BIN_X::OnClick() {
    modify([this](Saved &s) { s.x = uint8_t(std::lround(value())); });
}

MI_PURGE_BIN_RETRACT::MI_PURGE_BIN_RETRACT()
    : WiSpin(purge_bin::settings().retract / 10.f, retract_config, _("Filament pulled back\nUntil the print begins"), &img::nozzle_16x16) {}

void MI_PURGE_BIN_RETRACT::OnClick() {
    modify([this](Saved &s) { s.retract = uint8_t(std::lround(value() * 10)); });
}

MI_PURGE_BIN_SHOW::MI_PURGE_BIN_SHOW()
    : MenuLink(N_("Show the place\nThe head goes above the bin"), &img::move_16x16, expands_t::no) {}

void MI_PURGE_BIN_SHOW::click(IWindowMenu &) {
    if (may_start_measure()) {
        (void)try_gcode("G27 W2"); // la place des chargements : celle du bac
    }
}

ScreenPurgeBin::ScreenPurgeBin()
    : BasicScreenMenu(_("Purge bin")) {
    enable_lines();
}

/// Lu au départ d'une impression, et à chaque chargement : rien ne change en route
void ScreenPurgeBin::enable_lines() {
    lock_while_printing(Item<MI_PURGE_BIN_ON>());
    const bool printing = marlin_client::is_printing(), on = purge_bin::settings().on;
    const char *const why = printing ? ui::why::printing : N_("Turn the bin\non first");
    enable_or_say(Item<MI_PURGE_BIN_X>(), on && !printing, why);
    enable_or_say(Item<MI_PURGE_BIN_SHOW>(), on && !printing, why);
    enable_or_say(Item<MI_PURGE_BIN_RETRACT>(), on && !printing, why);
}

void ScreenPurgeBin::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP) {
        enable_lines();
    }
    BasicScreenMenu::windowEvent(sender, event, param);
}

} // namespace od3d
