/// @file
#include "screen_mpc_od3d.hpp"
#include "confirm_od3d.hpp"
#include "screen_calib_assistant_od3d.hpp" // confirm_stop_measure
#include "accelerometer_guide_od3d.hpp"
#include "menu_od3d.hpp"
#include "value_editor_od3d.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <feature/od3d/mpc_control_od3d.hpp>
#include <common/marlin_vars.hpp>
#include <cmath>
#include <cstdio>
#include <i18n.h>
#include <initializer_list>
#include <img_resources.hpp>
#include <inc/MarlinConfig.h>
#include <marlin_client.hpp>
#include <window_msgbox.hpp>

static_assert(ENABLED(OD3D_MPCTEMP), "Régulation MPC (F7) : CORE One sans INDX");

namespace od3d {

/// Calibration du modèle thermique : étapes, température de la buse, avancement ; un seul bouton, « Calibrer », qui
/// devient « Annuler » pendant la calibration (T107)
class ScreenMpcCalibration final : public ui::PageScreen {
public:
    ScreenMpcCalibration();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void update();
    void start();
    void show_steps();
    void show_status();

    // Ordre de construction = ordre de la molette
    Header header;
    MpcModel model;
    ui::Zone action;
    TabBar tabs;

    std::array<char, 16> temp_text {};
    std::array<char, 176> status_text {};
    bool pending = false; ///< M306 T envoyé, pas encore commencé
    uint16_t runs_at_request = 0;
    mpc::TuneStatus shown {};
    bool shown_pending = false;
    int16_t shown_temp = INT16_MIN;
};

namespace {

    constexpr const char *step_texts[4] = {
        N_("Cooling"),
        N_("Free heating"),
        N_("Measuring losses (fan)"),
        N_("Computing the model"),
    };

    /// Étape de la maquette pour une phase de la calibration (-1 : pas commencée, 4 : toutes faites)
    int8_t step_of(mpc::Phase phase) {
        switch (phase) {
        case mpc::Phase::idle:
            return -1;
        case mpc::Phase::cooling:
        case mpc::Phase::spin_down:
            return 0;
        case mpc::Phase::heating:
            return 1;
        case mpc::Phase::hold:
        case mpc::Phase::hold_fan:
            return 2;
        case mpc::Phase::done:
            return 4;
        case mpc::Phase::failed:
            break;
        }
        return -1;
    }

} // namespace

// ---- Régulation : PID / MPC ----

MI_NOZZLE_CONTROL::MI_NOZZLE_CONTROL()
    : MenuItemSelectMenu(_("Control\nPID (Prusa) or MPC, experimental")) {
    SetIconId(&img::temperature_16x16);
    set_behavior(Behavior::quick_cycle);
    refresh();
}

int MI_NOZZLE_CONTROL::item_count() const {
    return 2;
}

string_view_utf8 MI_NOZZLE_CONTROL::build_item_text(int index, StringViewUtf8ParamBase &) const {
    return string_view_utf8::MakeCPUFLASH(index == 1 ? "MPC (exp.)" : "PID");
}

void MI_NOZZLE_CONTROL::refresh() {
    const bool mpc_on = mpc::is_mpc_selected();
    if (current_item() != (mpc_on ? 1 : 0)) {
        set_current_item(mpc_on ? 1 : 0);
    }
    // REGL-16 : actif même sans calibration valable ; choisir le MPC le dit (on_item_selected, « Calibrez d'abord »)
    if (mpc::tune_status().running) {
        set_enabled(false);
    } else {
        lock_while_printing(*this); // son toucher dit « impression en cours » (audit du 22/12, n° 129)
    }
}

void MI_NOZZLE_CONTROL::Loop() {
    refresh();
}

bool MI_NOZZLE_CONTROL::on_item_selected(const OnItemSelectedArgs &args) {
    switch (mpc::set_mode(args.new_index == 1, marlin_client::is_printing())) {
    case mpc::ModeResult::ok:
        set_current_item(mpc::is_mpc_selected() ? 1 : 0);
        break;
    case mpc::ModeResult::printing:
        MsgBoxWarning(_("Not while printing."), Responses_Ok);
        break;
    case mpc::ModeResult::not_calibrated:
        MsgBoxWarning(_("Calibrate the MPC model first."), Responses_Ok);
        break;
    case mpc::ModeResult::tuning:
        MsgBoxWarning(_("Calibration in progress."), Responses_Ok);
        break;
    }
    return false; // valeur déjà posée d'après le mode réellement en service
}

// TRADA-29 : la durée du registre (calib_registry_od3d.hpp, Test::mpc), comme la ligne du menu Calibrage
MI_MPC_CALIBRATE::MI_MPC_CALIBRATE()
    : IWindowMenuItem(_("Calibrate MPC model\nAbout 12 min, nozzle up to 200 °C"), &img::calibrate_white_16x16,
        marlin_client::is_printing() ? is_enabled_t::no : is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_MPC_CALIBRATE::Loop() {
    lock_while_printing(*this); // REGL-15 : son toucher dit « impression en cours »
}

void MI_MPC_CALIBRATE::click(IWindowMenu &) {
    open_screen<ScreenMpcCalibration>();
}

ScreenFactory::Creator mpc_calibration_screen() {
    return ScreenFactory::Screen<ScreenMpcCalibration>;
}

string_view_utf8 mpc_error_text(mpc::Error e) {
    switch (e) {
    case mpc::Error::none:
        break;
    case mpc::Error::cancelled:
        return _("Measurement cancelled.");
    case mpc::Error::refused:
        return _("Not while printing.");
    case mpc::Error::interrupted:
        return _("Interrupted.\nNozzle temperature changed meanwhile: start again.");
    case mpc::Error::cooling_timeout:
        return _("The nozzle does not cool down steadily.\nKeep drafts away, then start again.");
    case mpc::Error::heating_timeout:
        return _("The nozzle did not get hot enough.\nNothing was changed. Start again.");
    case mpc::Error::overheat:
        return _("Nozzle too hot: stopped.\nLet it cool down, then start again.");
    case mpc::Error::hold_timeout:
        return _("The temperature does not settle.\nKeep drafts away, then start again.");
    case mpc::Error::bad_result:
        return _("Not reliable: measure again.\nNothing was changed.");
    case mpc::Error::no_memory:
        return _("Not enough memory, try again later.");
    }
    return string_view_utf8::MakeNULLSTR();
}

// ---- F8 : température selon le débit ----

namespace {

    constexpr NumericInputConfig flow_threshold_config {
        .min_value = mpc::flow_threshold_range.min,
        .max_value = mpc::flow_threshold_range.max,
    };

    constexpr NumericInputConfig flow_max_boost_config {
        .min_value = mpc::flow_max_boost_range.min,
        .max_value = mpc::flow_max_boost_range.max,
    };

} // namespace

// Vaut tout de suite, impression comprise : à l'arrêt, la hausse redescend en rampe
MI_FLOW_TEMP::MI_FLOW_TEMP()
    : WI_ICON_SWITCH_OFF_ON_t(mpc::flow_temp_enabled(), _("Flow temperature\nHotter before fast moves, MPC only"), &img::speed_16x16,
        mpc::is_mpc_selected() ? is_enabled_t::yes : is_enabled_t::no) {}

void MI_FLOW_TEMP::OnChange(size_t) {
    mpc::set_flow_temp_enabled(value());
}

void MI_FLOW_TEMP::Loop() {
    enable_or_say(*this, mpc::is_mpc_selected(), ui::why::mpc_only);
}

MI_FLOW_TEMP_THRESHOLD::MI_FLOW_TEMP_THRESHOLD()
    : MI_OD3D_NUMBER(_("Flow threshold\nThe temperature rises above it"), &img::nozzle_16x16, N_("Flow threshold"), flow_threshold_config, "mm3/s",
        mpc::flow_temp_threshold, mpc::set_flow_temp_threshold) {
    enable_or_say(*this, mpc::is_mpc_selected(), ui::why::mpc_only);
}

void MI_FLOW_TEMP_THRESHOLD::Loop() {
    MI_OD3D_NUMBER::Loop();
    enable_or_say(*this, mpc::is_mpc_selected(), ui::why::mpc_only);
}

MI_FLOW_TEMP_MAX_BOOST::MI_FLOW_TEMP_MAX_BOOST()
    : MI_OD3D_NUMBER(_("Maximum rise\n+1 °C per mm3/s above the threshold"), &img::temperature_16x16, N_("Maximum rise"), flow_max_boost_config, "\xC2\xB0" "C",
        mpc::flow_temp_max_boost, mpc::set_flow_temp_max_boost) {
    enable_or_say(*this, mpc::is_mpc_selected(), ui::why::mpc_only);
}

void MI_FLOW_TEMP_MAX_BOOST::Loop() {
    MI_OD3D_NUMBER::Loop();
    enable_or_say(*this, mpc::is_mpc_selected(), ui::why::mpc_only);
}

MI_FLOW_TEMP_BOOST::MI_FLOW_TEMP_BOOST()
    : MenuItemAutoUpdatingLabel(_("Current rise"), "+%d \xC2\xB0" "C", [](auto *) -> int {
        return mpc::flow_temp_current_boost();
    }) {
    SetIconId(&img::temperature_16x16);
}

// ---- Écran de la calibration ----

ScreenMpcCalibration::ScreenMpcCalibration()
    : ui::PageScreen(true, ui::paint<MpcModel, draw_mpc>, &model, &model.chrome, style::page_area)
    , header(this, _("MPC calibration"), true)
    , action(this, foot_button(0, 0b001), tag_foot)
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant la calibration
    model.foot.lines = mpc_lines;
    model.temp = ui::raw(temp_text.data());
    for (uint8_t i = 0; i < model.steps.size(); ++i) {
        model.steps[i].text = ui::tr(step_texts[i]);
    }
    shown = mpc::tune_status();
    show_steps();
    show_status();
    update();
    action.SetFocus();
}

void ScreenMpcCalibration::show_steps() {
    using Mark = ui::StepSpec::Mark;
    const bool failed = !shown.running && shown.phase == mpc::Phase::failed;
    // Étape en cours, -1 : aucune ; 4 : toutes faites. Après un échec, celle où il est arrivé (audit du 22/12, n° 117), sauf
    // si le calcul rejette le modèle (CAL-12) : c'est lui, pas la mesure d'avant
    const int8_t current_step = !failed ? step_of(shown.phase) : shown.error == mpc::Error::bad_result ? int8_t(3) : step_of(shown.reached);
    for (int8_t i = 0; i < int8_t(model.steps.size()); ++i) {
        model.steps[i].mark = i < current_step ? Mark::done : i == current_step ? (failed ? Mark::failed : Mark::current) : Mark::todo;
    }
    mark(mpc_panel());
}

void ScreenMpcCalibration::show_status() {
    if (shown_pending) {
        show_note(*this, model.foot, status_text, _("Starting..."), style::Tone::neutral, true);
    } else if (shown.running) {
        StringViewUtf8Parameters<8> params;
        show_note(*this, model.foot, status_text, _("Keep the bed clear\n%d%%, about %d min left").formatted(params, int(shown.progress), minutes_to_go(calib_registry::entry(calib_registry::Test::mpc).minutes, shown.progress)), style::Tone::neutral, true,
            int8_t(std::min<uint8_t>(shown.progress, 100)));
    } else if (shown.phase == mpc::Phase::done) {
        // MPC déjà choisi : le nouveau modèle sert tout de suite (audit du 22/12, n° 116)
        show_note(*this, model.foot, status_text,
            mpc::is_mpc_selected() ? _("Good: already applied.\nThe MPC regulation uses the new model.") : _("Good: model saved.\nTo use it, choose MPC under \"Control\"."), style::Tone::ok);
    } else if (shown.phase == mpc::Phase::failed) {
        const style::Tone tone = shown.error == mpc::Error::cancelled ? style::Tone::neutral
            : shown.error == mpc::Error::refused                      ? style::Tone::warning
                                                                      : style::Tone::danger;
        show_note(*this, model.foot, status_text, mpc_error_text(shown.error), tone);
    } else {
        show_note(*this, model.foot, status_text, _("Makes the nozzle temperature steadier. Keep the bed clear; the fan runs at times. About 12 min."));
    }
}

void ScreenMpcCalibration::update() {
    const mpc::TuneStatus st = mpc::tune_status();
    if (pending && (st.running || st.runs != runs_at_request)) {
        pending = false;
    }
    if (st.phase != shown.phase || st.error != shown.error || st.progress != shown.progress || st.running != shown.running || pending != shown_pending) {
        shown = st;
        shown_pending = pending;
        show_steps();
        show_status();
    }

    const int16_t temp = int16_t(std::lround(marlin_vars().active_hotend().temp_nozzle.get()));
    if (temp != shown_temp) {
        shown_temp = temp;
        snprintf(temp_text.data(), temp_text.size(), "%d °C", int(temp));
        mark(ui::panel_head(mpc_panel()));
    }

    const bool busy = st.running || pending;
    // Un seul bouton : « Calibrer », « Annuler » pendant la calibration ; ECR-2 : pas pendant l'assistant, l'accéléromètre
    // est peut-être sur la buse
    show_action(*this, model.foot, action, busy, busy || (!marlin_client::is_printing() && !measure_running() && !calibration_assistant_active()), N_("Start"), &img::print_16x16);
    spin_note(*this, model.chrome, model.foot);
}

void ScreenMpcCalibration::start() {
    // La même question courte que les autres mesures (audit du 22/12, n° 112) ; gardes revues après elle, une impression
    // ayant pu partir du réseau pendant qu'elle attendait
    if (!may_start_measure() || !confirm(_("Start the measurement?\nThe bed must be clear. The nozzle heats up to 200 °C for about 12 min."), style::Tone::neutral, ui::tr(N_("Start")), ui::tr(N_("Not now"))) || !may_start_measure()) {
        return;
    }
    const uint16_t before = mpc::tune_status().runs;
    if (marlin_client::gcode_try("M306 T") == marlin_client::GcodeTryResult::Submitted) {
        runs_at_request = before;
        pending = true;
    }
}

void ScreenMpcCalibration::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::CHILD_CLICK: {
        const uint8_t tag = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        if (tag == tag_foot) {
            // Le clic fait ce que dit le libellé affiché : « Annuler » devenu « Lancer » sous le doigt à la fin d'une mesure ne relance rien
            if (model.foot.buttons[0].look == ui::Look::outline) {
                if ((mpc::tune_status().running || pending) && confirm_stop_measure()) { // pendant une série de l'assistant : il passe à la suivante
                    mpc::request_cancel(); // aussi avant le début : M306 T s'arrêtera aussitôt
                }
            } else {
                start();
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
