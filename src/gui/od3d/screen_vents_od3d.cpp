/// @file
#include "screen_vents_od3d.hpp"

#include "accelerometer_guide_od3d.hpp" // may_start_measure
#include "atelier_od3d.hpp" // try_gcode
#include "confirm_od3d.hpp"
#include "widgets_od3d.hpp"

#include <cmath>
#include <config_store/store_instance.hpp>
#include <feature/od3d/store_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <marlin_stubs/feature/automatic_chamber_vents/automatic_chamber_vents.hpp>

namespace od3d {

MI_VENTS::MI_VENTS()
    : MenuLink(N_("Top vents\nOff, automatic or by hand"), &img::vent_16x16) {}

void MI_VENTS::click(IWindowMenu &) {
    open_screen<ScreenVents>();
}

MI_VENT_TEST::MI_VENT_TEST(bool close)
    : MenuLink(close ? N_("Close the vents now") : N_("Open the vents now"), &img::vent_16x16, expands_t::no)
    , close(close) {}

void MI_VENT_TEST::click(IWindowMenu &) {
    if (may_start_measure() && confirm(N_("The head goes to the lever and pushes it.\nStay near the power switch the first time."), style::Tone::neutral, N_("Start"), N_("Not now"))) {
        (void)try_gcode(close ? "M870 C" : "M870 O");
    }
}

#if !HAS_INDX()
namespace {

    using vents::Place;

    constexpr auto place_labels = std::to_array<const char *>({
        N_("Line of the lever (Y)"),
        N_("Open: starts at (X)"),
        N_("Open: pushes to (X)"),
        N_("Close: starts at (X)"),
        N_("Close: pushes to (X)"),
    });

    int16_t &field(Place &p, uint8_t which) {
        int16_t *const fields[] = { &p.y, &p.open_from, &p.open_to, &p.close_from, &p.close_to };
        return *fields[which];
    }

    const NumericInputConfig &place_config(uint8_t which) {
        const auto make = [](float lo, float hi) { return NumericInputConfig { .min_value = lo, .max_value = hi, .unit = Unit::millimeter }; };
        const vents::Limits l = automatic_chamber_vents::limits();
        static const NumericInputConfig x = make(l.x_min, l.x_max), y = make(l.y_min, l.y_safe - 1);
        return which == 0 ? y : x;
    }

    /// Ce que l'écran montre : la place de l'utilisateur même si elle est encore fausse, sinon celle de Prusa
    Place shown() {
        const Place p = od3d_store().od3d_vents.get();
        return p.custom ? p : automatic_chamber_vents::place();
    }

} // namespace

MI_VENT_CUSTOM::MI_VENT_CUSTOM()
    : WI_ICON_SWITCH_OFF_ON_t(od3d_store().od3d_vents.get().custom != 0, _("My own lever\nOff: at Prusa's place"), &img::move_16x16) {}

void MI_VENT_CUSTOM::OnChange(size_t) {
    Place p = shown(); // au départ, la place de Prusa
    p.custom = value();
    od3d_store().od3d_vents.set(p.custom ? p : Place {});
    Screens::Access()->recreate_current();
}

MI_VENT_PLACE::MI_VENT_PLACE(uint8_t which)
    : WiSpin(
        [which] {
            Place p = shown();
            return field(p, which);
        }(),
        place_config(which), _(place_labels[which]), &img::width_16x16)
    , which(which) {}

void MI_VENT_PLACE::OnClick() {
    Place p = shown();
    field(p, which) = int16_t(std::lround(value()));
    od3d_store().od3d_vents.set(p);
}
#endif

ScreenVents::ScreenVents()
    : BasicScreenMenu(_("Top vents")) {
    Item<MI_SWITCH_VENT_MECHANISM>().SetIconId(&img::vent_16x16);
    enable_lines();
}

void ScreenVents::enable_lines() {
    const bool printing = marlin_client::is_printing();
    lock_while_printing(Item<MI_SWITCH_VENT_MECHANISM>());
#if !HAS_INDX()
    const Place p = od3d_store().od3d_vents.get();
    const bool wrong = p.custom && !vents::valid(p, automatic_chamber_vents::limits());
    const char *const no_test = printing ? ui::why::printing : N_("Impossible place:\npush 5 to 60 mm");
    lock_while_printing(Item<MI_VENT_CUSTOM>());
    const auto place = [&](IWindowMenuItem &item) {
        enable_or_say(item, p.custom && !printing, printing ? ui::why::printing : N_("Turn on\nMy own lever first"));
    };
    place(Item<MI_VENT_PLACE_N<0>>());
    place(Item<MI_VENT_PLACE_N<1>>());
    place(Item<MI_VENT_PLACE_N<2>>());
    place(Item<MI_VENT_PLACE_N<3>>());
    place(Item<MI_VENT_PLACE_N<4>>());
#else
    constexpr bool wrong = false;
    const char *const no_test = ui::why::printing;
#endif
    enable_or_say(Item<MI_VENT_TEST_N<false>>(), !printing && !wrong, no_test);
    enable_or_say(Item<MI_VENT_TEST_N<true>>(), !printing && !wrong, no_test);
}

void ScreenVents::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP) {
        enable_lines();
    }
    BasicScreenMenu::windowEvent(sender, event, param);
}

} // namespace od3d
