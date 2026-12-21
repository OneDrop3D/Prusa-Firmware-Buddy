/// @file
#include "screen_wiper_od3d.hpp"

#include "atelier_od3d.hpp" // try_gcode
#include "screen_move_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <cmath>
#include <config_store/store_instance.hpp>
#include <cstdio>
#include <feature/od3d/wiper_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <window_msgbox.hpp>

namespace od3d {

namespace {

    using wiper::Action;
    using wiper::Saved;

    constexpr auto kinds = std::to_array<const char *>({ N_("None"), N_("Prusa brush"), N_("Silicone pad"), N_("Other brush") });
    static_assert(kinds.size() == size_t(wiper::Kind::count));
    constexpr auto mounts = std::to_array<const char *>({ N_("On the bed"), N_("On the frame") });
    static_assert(mounts.size() == size_t(wiper::Mount::count));

    constexpr auto value_labels = std::to_array<const char *>({
        N_("Save corner 1\nWhere the nozzle arrives"),
        N_("Save corner 2\nThe opposite corner"),
        N_("Save height\nNozzle just touching the top"),
        N_("Add a row\nNozzle in the middle of it"),
        N_("Last cleaning"),
    });
    constexpr uint8_t last_cleaning = value_labels.size() - 1;

    constexpr NumericInputConfig every_config = {
        .max_value = wiper::max_layers,
        .step = 10,
        .special_value = 0,
    };
    constexpr NumericInputConfig depth_config = {
        .max_value = 2,
        .step = 0.1f,
        .max_decimal_places = 1,
        .unit = Unit::millimeter,
    };
    constexpr NumericInputConfig passes_config = {
        .min_value = 1,
        .max_value = 20,
    };

    template <typename F>
    void modify(F &&f) {
        Saved s = wiper::settings();
        f(s);
        wiper::set_settings(s);
    }

    bool not_printing() {
        if (marlin_client::is_printing()) {
            MsgBoxWarning(_("Not while printing."), Responses_Ok);
            return false;
        }
        return true;
    }

    bool send(Action action) {
        char gcode[12];
        snprintf(gcode, sizeof(gcode), "M2031 S%u", unsigned(action));
        return not_printing() && try_gcode(gcode);
    }

    const char *result_text() {
        using R = wiper::Result;
        switch (wiper::last_result()) {
        case R::none:
            return N_("None");
        case R::done:
            return N_("Done");
        case R::not_placed:
            return N_("No position");
        case R::ceiling:
            return N_("Print too tall");
        case R::print_near:
            return N_("Print too close");
        case R::not_homed:
            return N_("Not homed");
        case R::failed:
            return N_("Failed");
        }
        return "";
    }

    void print_value(uint8_t which, const std::span<char> &out) {
        const Saved s = wiper::settings();
        const auto corner = [&](bool known, int16_t x, int16_t y) {
            if (known) {
                snprintf(out.data(), out.size(), "%.1f %.1f", double(wiper::mm(x)), double(wiper::mm(y)));
            } else {
                snprintf(out.data(), out.size(), "--");
            }
        };
        switch (which) {
        case 0:
            return corner(s.known & Saved::corner_a, s.ax, s.ay);
        case 1:
            return corner(s.known & Saved::corner_b, s.bx, s.by);
        case 2:
            if (s.known & Saved::height) {
                snprintf(out.data(), out.size(), "%.2f mm", double(wiper::mm(s.z)));
            } else {
                snprintf(out.data(), out.size(), "--");
            }
            return;
        case 3:
            snprintf(out.data(), out.size(), "%u/%u", unsigned(s.rows), unsigned(wiper::max_rows));
            return;
        default:
            _(result_text()).copyToRAM(out.data(), out.size());
        }
    }

} // namespace

MI_WIPER::MI_WIPER()
    : IWindowMenuItem(_("Nozzle wiper\nCleans every few layers"), &img::nozzle_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_WIPER::click(IWindowMenu &) {
    open_screen<ScreenWiper>();
}

MI_WIPER_KIND::MI_WIPER_KIND()
    : MenuItemSelectMenu(_("Wiper type")) {
    SetIconId(&img::nozzle_16x16);
    set_current_item(int(wiper::settings().kind));
}

int MI_WIPER_KIND::item_count() const {
    return int(kinds.size());
}

string_view_utf8 MI_WIPER_KIND::build_item_text(int index, StringViewUtf8ParamBase &) const {
    return _(kinds[size_t(index)]);
}

bool MI_WIPER_KIND::on_item_selected(const OnItemSelectedArgs &args) {
    if (!not_printing()) {
        return false;
    }
    const auto kind = wiper::Kind(args.new_index);
    if (kind == wiper::Kind::prusa) {
        config_store().nozzle_cleaner_lite_installed.set(true); // le même réglage que « Matériel » : Prusa s'en sert au départ
    }
    wiper::set_settings(wiper::with_preset(wiper::settings(), kind));
    open_screen<ScreenWiper>(); // toutes les lignes ont pu changer
    return true;
}

MI_WIPER_EVERY::MI_WIPER_EVERY()
    : WiSpin(wiper::settings().every, every_config, _("Clean every (layers)\nWhen the print leaves room"), &img::print_16x16) {}

void MI_WIPER_EVERY::OnClick() {
    modify([this](Saved &s) { s.every = uint16_t(std::lround(value())); });
}

MI_WIPER_MOUNT::MI_WIPER_MOUNT()
    : MenuItemSelectMenu(_("Mounted")) {
    SetIconId(&img::heatbed_16x16);
    set_current_item(int(wiper::settings().mount));
}

int MI_WIPER_MOUNT::item_count() const {
    return int(mounts.size());
}

string_view_utf8 MI_WIPER_MOUNT::build_item_text(int index, StringViewUtf8ParamBase &) const {
    return _(mounts[size_t(index)]);
}

bool MI_WIPER_MOUNT::on_item_selected(const OnItemSelectedArgs &args) {
    const auto mount = wiper::Mount(args.new_index);
    if (!not_printing() || (wiper::settings().kind == wiper::Kind::prusa && mount != wiper::Mount::bed)) {
        return false; // la brosse de Prusa est sur le plateau
    }
    modify([mount](Saved &s) { s.mount = mount; });
    return true;
}

MI_WIPER_MOVE::MI_WIPER_MOVE()
    : IWindowMenuItem(_("Move axes\nBring the nozzle to the wiper"), &img::move_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_WIPER_MOVE::click(IWindowMenu &) {
    if (not_printing()) {
        open_screen<ScreenMove>();
    }
}

MI_WIPER_HAND::MI_WIPER_HAND()
    : IWindowMenuItem(_("Place by hand\nMotors off, then measured"), &img::move_16x16, is_enabled_t::yes, is_hidden_t::no) {}

void MI_WIPER_HAND::click(IWindowMenu &) {
    if (!send(Action::release)) {
        return;
    }
    if (MsgBoxInfo(_("The head is free. Push it gently by hand to the wiper, then take your hand out. The bed goes down, the printer measures where the head was and brings it back there. Is the head in place?"), Responses_YesNo) == Response::Yes) {
        (void)send(Action::measure);
    }
}

MI_WIPER_VALUE::MI_WIPER_VALUE(uint8_t which)
    : WI_LAMBDA_LABEL_t(_(value_labels[which]), [which](const std::span<char> &buffer) { print_value(which, buffer); })
    , which(which)
    , revision(wiper::revision()) {
    SetIconId(which == last_cleaning ? &img::info_16x16 : &img::move_16x16);
}

void MI_WIPER_VALUE::click(IWindowMenu &) {
    if (which != last_cleaning) {
        (void)send(Action(uint8_t(Action::corner_a) + which));
    }
}

void MI_WIPER_VALUE::Loop() {
    if (revision != wiper::revision()) {
        revision = wiper::revision();
        InValidateExtension();
    }
}

MI_WIPER_ROWS_CLEAR::MI_WIPER_ROWS_CLEAR()
    : IWindowMenuItem(_("Clear rows\nWipes in zigzag instead"), &img::cycle_16x16, is_enabled_t::yes, is_hidden_t::no) {}

void MI_WIPER_ROWS_CLEAR::click(IWindowMenu &) {
    (void)send(Action::clear_rows);
}

MI_WIPER_DEPTH::MI_WIPER_DEPTH()
    : WiSpin(wiper::settings().depth / 10.f, depth_config, _("Depth\nBelow the saved height"), &img::nozzle_16x16) {}

void MI_WIPER_DEPTH::OnClick() {
    modify([this](Saved &s) { s.depth = uint8_t(std::lround(value() * 10)); });
}

MI_WIPER_PASSES::MI_WIPER_PASSES()
    : WiSpin(wiper::settings().passes, passes_config, _("Passes\nBack and forth"), &img::cycle_16x16) {}

void MI_WIPER_PASSES::OnClick() {
    modify([this](Saved &s) { s.passes = uint8_t(std::lround(value())); });
}

MI_WIPER_TEST::MI_WIPER_TEST()
    : IWindowMenuItem(_("Clean now\nStay near the power switch"), &img::ok_color_16x16, is_enabled_t::yes, is_hidden_t::no) {}

void MI_WIPER_TEST::click(IWindowMenu &) {
    if (not_printing() && MsgBoxQuestion(_("Any print left on the bed would hit the head. Is the bed empty?"), Responses_YesNo) == Response::Yes) {
        (void)send(Action::clean);
    }
}

ScreenWiper::ScreenWiper()
    : BasicScreenMenu(_("Nozzle wiper")) {}

} // namespace od3d
