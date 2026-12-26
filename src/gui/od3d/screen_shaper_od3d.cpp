/// @file
#include "screen_shaper_od3d.hpp"
#include "accelerometer_guide_od3d.hpp" // show_note
#include "menu_od3d.hpp" // section_tab
#include "screen_calib_assistant_od3d.hpp" // confirm_stop_measure

#include <cstdio>
#include <cstring>
#include <config_store/store_instance.hpp>
#include <feature/od3d/calib_assistant_od3d.hpp>
#include <feature/od3d/shaper_curve_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <Marlin/src/feature/input_shaper/input_shaper_config.hpp>
#include <ScreenHandler.hpp>

namespace od3d {

namespace {

    using calib_registry::no_value;
    using calib_registry::Test;

    bool measuring() {
        const auto p = calib_assistant::progress();
        return p.running && p.step.test == Test::input_shaper;
    }

    DampingCurves::Curve curve_of(uint8_t axis) {
        const shaper_curve::Axis &a = shaper_curve::axes[axis];
        return { a.gain2, a.count.load() };
    }

} // namespace

ScreenShaper::ScreenShaper()
    : ui::PageScreen(true, ui::paint<DampingModel, draw_damping>, &model, &model.chrome, style::page_area)
    , header(this, _("Input Shaper"), true)
    , action(this, foot_button(0, 0b101), tag_foot)
    , close(this, foot_button(2, 0b101), tag_foot + 2)
    , curves(this, damping_curves(), curve_of)
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // reste ouvert pendant la mesure
    model.foot.lines = damping_lines;
    model.foot.buttons[2] = { .label = ui::tr(N_("Hide")), .look = ui::Look::outline }; // un repli, en dernière colonne ; « Fermer » au 1er update() si rien ne tourne (cancel_shown)
    for (uint8_t a = 0; a < 2; ++a) {
        model.axes[a] = { .label = ui::raw(a == 0 ? "X" : "Y"), .value = ui::raw(value_buf[a].data()), .sub = ui::raw(sub_buf[a].data()), .big = true };
    }
    snprintf(range_buf.data(), range_buf.size(), "%d-%d Hz", shaper_curve::start_hz, shaper_curve::start_hz + int(shaper_curve::points) - 1);
    model.range = ui::raw(range_buf.data());
    update();
    close.SetFocus();
}

void ScreenShaper::update() {
    const uint8_t x = shaper_curve::axes[0].count, y = shaper_curve::axes[1].count;
    const bool running = measuring();
    if (running) {
        show_action(*this, model.foot, action, true, true, N_("Start"), &img::print_16x16); // occupé : « Annuler »
        keep_wizard_aborted();
    }
    if (running != cancel_shown) {
        cancel_shown = running;
        if (!running) { // rien à annuler : « Fermer » prend toute la rangée
            model.foot.buttons[0] = {};
            enable_button(*this, model.foot, action, 0, false);
        }
        action.set_visible(running);
        model.foot.buttons[2].label = running ? ui::tr(N_("Hide")) : ui::tr(N_("Close")); // la mesure continue sans la page
        close.move(foot_button(model.foot, 2));
        mark(layout::footer);
    }
    const uint16_t now = uint16_t(x | y << 7 | running << 14);
    if (now == shown) {
        return;
    }
    shown = now;

    const calib_registry::Numbers &before = calib_assistant::numbers_before(Test::input_shaper);
    for (uint8_t a = 0; a < 2; ++a) {
        const input_shaper::AxisConfig filter = config_store().get_input_shaper_axis_config(a == 0 ? X_AXIS : Y_AXIS);
        snprintf(value_buf[a].data(), value_buf[a].size(), "%s %.1f Hz", input_shaper::to_string(filter.type), static_cast<double>(filter.frequency));
        sub_buf[a][0] = '\0';
        if (!running && before[2 * a + 1] != no_value) {
            char word[12];
            _("before").copyToRAM(word, sizeof(word));
            snprintf(sub_buf[a].data(), sub_buf[a].size(), "%s %s %.1f Hz", word, input_shaper::to_string(input_shaper::Type(before[2 * a])), before[2 * a + 1] / 10.0);
        }
        model.measured[a] = shaper_curve::axes[a].count > 0;
    }
    mark(damping_values());
    model.curve = x || y;
    curves.set_visible(model.curve);
    curves.Invalidate();
    mark(damping_well());

    if (running) {
        const bool on_y = x == shaper_curve::points;
        const int percent = int((on_y ? y : x) * 100 / shaper_curve::points);
        StringViewUtf8Parameters<32> params;
        show_note(*this, model.foot, note_text, _("Measuring %c axis... %d%%").formatted(params, on_y ? 'Y' : 'X', percent), style::Tone::neutral, true, int8_t(percent));
        return;
    }
    // Vibrations restantes contre le filtre d'avant : les mêmes chiffres que le détail du bilan
    const calib_registry::Numbers &after = calib_assistant::numbers_after(Test::input_shaper);
    if (after[6] == no_value || after[7] == no_value) {
        show_note(*this, model.foot, note_text, string_view_utf8::MakeNULLSTR());
        return;
    }
    StringViewUtf8Parameters<16> params;
    const bool better = after[6] >= 0 && after[7] >= 0;
    show_note(*this, model.foot, note_text,
        (better ? _("Good: already applied.\nVibrations vs before (estimated):\nX %+d%%, Y %+d%%") : _("Applied, but more vibrations than before.\nEstimated: X %+d%%, Y %+d%%. Measure again."))
            .formatted(params, -int(after[6]), -int(after[7])),
        better ? style::Tone::ok : style::Tone::warning);
}

void ScreenShaper::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP) {
        update();
    } else if (event == GUI_event_t::CHILD_CLICK && reinterpret_cast<uintptr_t>(param) == tag_foot) {
        if (measuring()) {
            (void)confirm_stop_measure(); // l'assistant passe à la suivante ; le reste est dans update()
        }
        update();
        return;
    } else if (event == GUI_event_t::CHILD_CLICK && reinterpret_cast<uintptr_t>(param) == tag_foot + 2) {
        Screens::Access()->close_screen();
        return;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

} // namespace od3d
