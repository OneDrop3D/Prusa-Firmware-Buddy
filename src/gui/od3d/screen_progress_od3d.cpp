/// @file
#include "screen_progress_od3d.hpp"
#include "confirm_od3d.hpp"

#include "op_status_gui_od3d.hpp"

#include <algorithm>
#include <client_response_texts.hpp>
#include <common/error_code_mangle.hpp>
#include <cstdio>
#include <cstring>
#include <feature/od3d/load_cancel_od3d.hpp>
#include <find_error.hpp>
#include <i18n.h>
#include <marlin_client.hpp>
#include <option/has_anfc.h>
#include <option/has_extruder_fsensor.h>
#include <option/has_indx.h>
#include <option/has_loadcell.h>
#include <option/has_mmu2.h>
#include <option/has_side_fsensor.h>
#include <timing.h>
#include <utils/string_builder.hpp>
#if HAS_MMU2()
    #include <feature/prusa/MMU2/mmu2_mk4.h>
    #include <mmu2/mmu2_error_converter.h>
#endif

namespace od3d {

namespace {

    using Phase = PhasesLoadUnload;

    /// Le MMU n'a toujours pas répondu : la même erreur a pu revenir sans changer de phase, les boutons se rallument
    constexpr uint32_t answer_ms = 3000;

    /// L'écran d'erreur du MMU
    bool is_mmu_error([[maybe_unused]] Phase phase) {
#if HAS_MMU2()
        return phase == Phase::MMU_ERRWaitingForUser;
#else
        return false;
#endif
    }

    /// « Stop » y arrête l'impression
    bool stops_print(Phase phase) {
        return is_mmu_error(phase) && marlin_client::is_printing();
    }

    style::Tone tone_of(ErrType type) {
        switch (type) {
        case ErrType::ERROR:
            return style::Tone::danger;
        case ErrType::WARNING:
            return style::Tone::warning;
        default:
            return style::Tone::neutral; // USER_ACTION, CONNECT : une consigne
        }
    }

} // namespace

ScreenLoadUnload::ScreenLoadUnload()
    : header(this, ui::tr(N_("Filament")), false)
    , zones(this, [](uint8_t i) { return i < LoadErrorModel::arrow ? load_error_button(i, i + 1) : load_error_arrow(i > LoadErrorModel::arrow); }) {
    bounds_ = load_error_area; // la page sous l'en-tête, qui est sa propre fenêtre
    header.set_inert(); // ni bandeau (cet écran nomme l'action échouée), ni températures à ouvrir par-dessus la machine
    SetBackColor(style::screen);
    ClrMenuTimeoutClose(); // comme les écrans FSM de Prusa
}

void ScreenLoadUnload::Change(fsm::BaseData new_data) {
    const Phase new_phase = GetEnumFromPhaseIndex<Phase>(new_data.GetPhase());
    // Une autre erreur du MMU garde la même phase : seules ses données (l'erreur) changent
    const bool changed = !has_data || new_phase != phase || (is_mmu_error(new_phase) && new_data.GetData() != data.GetData());
    data = new_data;
    has_data = true;
    if (changed) {
        phase = new_phase;
        enter_phase();
    }
}

void ScreenLoadUnload::enter_phase() {
    // L'erreur (titre, texte, code, type) et ses boutons : ceux de l'ancienne fenêtre, eux-mêmes ceux de Prusa
    const char *title = nullptr;
    const char *text = nullptr;
    uint16_t code = 0;
    ErrType type = ErrType::WARNING;
    responses = {};
    const PhaseResponses &available = ClientResponses::get_available_responses(FSMAndPhase(phase));
    for (size_t i = 0, n = 0; i < available.size() && n < responses.size(); ++i) {
        if (available[i] != Response::_none) {
            responses[n++] = available[i];
        }
    }

    switch (phase) {
#if HAS_MMU2()
    case Phase::MMU_ERRWaitingForUser: {
        // L'erreur du MMU et ses boutons à leur place (gauche, milieu, droite), tassés : une erreur à un bouton (« Filament
        // éjecté » : Continuer) l'a au milieu ; ceux de la phase sont d'abord effacés (retour du 26/11)
        const auto *desc = fsm::deserialize_data<const MMU2::MMUErrDesc *>(data.GetData());
        title = desc->err_title;
        text = desc->err_text;
        code = std::to_underlying(desc->err_code);
        type = desc->type;
        responses = {};
        size_t n = 0;
        for (const auto button : desc->buttons) {
            if (const Response r = MMU2::ButtonOperationToResponse(button); r != Response::_none && n < responses.size()) {
                responses[n++] = r;
            }
        }
        // « Arrêter l'impression » en plus, pour intervenir sur le MMU : l'impression s'arrête et le MMU redémarre
        // (mmu2_reporting.cpp). Hors impression, « Arrêter » (19/12 : un filament bloqué ne laissait que « Réessayer ») ;
        // pas pour une consigne (« Filament éjecté » : Continuer)
        const bool can_leave = marlin_client::is_printing() || (type != ErrType::USER_ACTION && load_cancel::instance.can_give_up());
        if (can_leave && n < responses.size() && std::ranges::find(responses, Response::Stop) == responses.end()) {
            responses[n] = Response::Stop;
        }
        break;
    }
#endif
#if HAS_LOADCELL() && HAS_EXTRUDER_FSENSOR()
    case Phase::FilamentStuck: {
        const auto &err = find_error(ErrCode::ERR_MECHANICAL_STUCK_FILAMENT_DETECTED);
        title = err.err_title;
        text = err.err_text;
        code = std::to_underlying(err.err_code);
        type = err.type;
        break;
    }
#endif
#if HAS_SIDE_FSENSOR() && HAS_EXTRUDER_FSENSOR()
    case Phase::LoadingObstruction_stoppable:
    case Phase::LoadingObstruction_unstoppable: {
        const auto &err = find_error(ErrCode::ERR_MECHANICAL_LOADING_OBSTRUCTION);
        title = err.err_title;
        text = err.err_text;
        code = std::to_underlying(err.err_code);
        type = err.type;
        break;
    }
#endif
#if HAS_INDX()
    case Phase::FilamentCalibrationFailed:
        // IF-07 : le titre et le texte de ScreenFilamentChange (Réessayer / Décharger)
        title = N_("Filament Calibration Failed");
        text = N_("Make sure the filament is properly inserted.");
        type = ErrType::USER_ACTION;
        break;
#endif
    default:
        // Une phase qui n'est pas une erreur (l'écran se ferme au tour suivant) : son texte, ses réponses
        text = op_status::instruction_text(std::to_underlying(phase));
        break;
    }

    model.answered = false;
    model.tone = tone_of(type);
    model.title = title ? ui::tr(title) : ui::tr(N_("Filament"));
    model.text[0] = '\0';
    if (text) {
        ui::copy_tr(model.text, text); // au-delà de 159 octets : en RAM (Frame::chars)
    }
    model.link[0] = '\0';
    if (code) {
        // Le lien d'aide de Prusa (TextErrorUrlWindow), sans le QR
        snprintf(model.link.data(), model.link.size(), "prusa.io/%05u", unsigned(map_error_code(ErrCode(code))));
    }

    uint8_t n = 0;
    while (n < responses.size() && responses[n] != Response::_none) {
        ++n;
    }
    bool primary_used = false;
    for (uint8_t i = 0; i < n; ++i) {
        const Response r = responses[i];
        if (r == Response::Stop) {
            // La purge n'a jamais cet écran (une étape) : son « Arrêter » est dans le bandeau (UI-02)
            model.buttons[i] = ui::tr(stops_print(phase) ? N_("Stop the print") : N_("Stop"));
            model.looks[i] = ui::Look::danger; // DESIGN-48 : rouge, comme sur l'écran Impression
        } else {
            model.buttons[i] = ui::tr(op_status::response_text(r, std::to_underlying(phase)));
            model.looks[i] = primary_used ? ui::Look::raised : ui::Look::primary;
            primary_used = true;
        }
    }
    model.count = n;
    for (uint8_t i = 0; i < responses.size(); ++i) {
        if (i < n) {
            zones[i].Show();
            zones[i].enable(true);
            zones[i].move(load_error_button(i, n));
        } else {
            zones[i].enable(false);
            zones[i].Hide();
        }
    }
    if (n) {
        zones[0].SetFocus();
    }
    update_during();
    model.selector[0] = '\0';
    for (const uint8_t i : { LoadErrorModel::arrow, uint8_t(LoadErrorModel::arrow + 1) }) {
        zones[i].enable(false);
        zones[i].Hide();
    }
    update_selector();
    mark(bounds_);
}

void ScreenLoadUnload::update_selector() {
    std::array<char, 32> now {};
#if HAS_MMU2()
    if (is_mmu_error(phase) && MMU2::mmu2.SelectorCanMove()) {
        const uint8_t at = MMU2::mmu2.SelectorSlot();
        if (at == MMU2::MMU2::selector_park) {
            ui::copy_tr(now, N_("Selector: parked"));
        } else {
            ui::copy_tr(now, N_("Selector: slot %d"), int(at + 1));
        }
    }
#endif
    if (now == model.selector) {
        return;
    }
    const bool shown = now[0], was = model.selector[0];
    model.selector = now;
    for (const uint8_t i : { LoadErrorModel::arrow, uint8_t(LoadErrorModel::arrow + 1) }) {
        if (shown != was) {
            shown ? zones[i].Show() : zones[i].Hide();
            zones[i].enable(shown);
        }
    }
    mark(load_error_area);
}

void ScreenLoadUnload::update_during() {
    shown_serial = op_status::serial();
    std::array<char, 64> was = model.during;
    model.during[0] = '\0';
    const op_status::Failure &f = op_status::failure();
    if (f.shown()) {
        // « Chargement 2 · Insertion »
        std::array<char, 56> what;
        op_status::action_text(what, f.action, f.slot);
        if (const char *t = op_status::step_text(f.step)) {
            StringBuilder sb(std::span<char>(what).subspan(strlen(what.data())));
            sb.append_string(" \xC2\xB7 ");
            sb.append_string_view(_(t));
        }
        ui::copy_tr(model.during, N_("During: %s"), what.data());
    }
    if (was != model.during) {
        mark(load_error_area);
    }
}

void ScreenLoadUnload::respond(Response response) {
    op_status::respond(response);
    answered_ms = ticks_ms();
    model.answered = true;
    ui::copy_tr(model.during, response == Response::Stop ? N_("Stopping...") : N_("Starting..."));
    mark(load_error_area);
}

void ScreenLoadUnload::draw() {
    const bool whole = IsInvalid() || !getInvalidationRect().IsEmpty(); // 1er dessin, dialogue refermé
    if (whole) {
        mark(bounds_);
    }
    model.focus = focus();
    flush(ui::paint<LoadErrorModel, draw_load_error>, &model, Rect16(), getFirstNormal(), whole);
}

void ScreenLoadUnload::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::CHILD_CLICK: {
        const size_t i = reinterpret_cast<uintptr_t>(param);
#if HAS_MMU2()
        if (i >= LoadErrorModel::arrow) {
            if (!model.answered) {
                MMU2::mmu2.RequestSelectorStep(i > LoadErrorModel::arrow ? 1 : -1);
            }
            return;
        }
#endif
        if (i < responses.size() && responses[i] != Response::_none && !model.answered) {
            if (responses[i] == Response::Stop && stops_print(phase)) {
                // NAV-5 : arrêter l'impression se confirme, « Non » d'office, comme sur l'écran Impression. Pendant la question
                // la machine continue (op_status la suit) : rien n'est envoyé si ce n'est plus cette erreur
                const uint16_t asked = std::to_underlying(phase);
                if (!confirm(N_("Stop the print?\nIt cannot be resumed."), style::Tone::danger, N_("Stop the print"), N_("Back"))
                    || !op_status::now().active || op_status::now().phase != asked || !marlin_client::is_printing()) {
                    return;
                }
            }
            respond(responses[i]); // « Stop » depuis l'erreur : l'échec reste affiché ensuite
        }
        return;
    }
    case GUI_event_t::HELD_RELEASED:
        // L'appui long arrête, là où Prusa le permet ; jamais sur une erreur du MMU : il arrêterait l'impression, ou redémarrerait
        // le MMU
        if (!is_mmu_error(phase) && !model.answered && std::ranges::find(responses, Response::Stop) != responses.end()) {
            respond(Response::Stop);
        }
        return;
    case GUI_event_t::LOOP:
        if (model.answered && ticks_diff(ticks_ms(), answered_ms) >= int32_t(answer_ms)) {
            model.answered = false;
            update_during();
        } else if (!model.answered && op_status::serial() != shown_serial) {
            update_during(); // op_status suit la machine à 50 ms près : l'échec arrive un tour après la phase
        }
        update_selector();
        break;
    default:
        break;
    }
    screen_t::windowEvent(sender, event, param);
}

void ScreenLoadUnload::InitState(screen_init_variant var) {
    if (auto fsm_data = var.GetFsmBaseData()) {
        Change(*fsm_data);
    }
}

screen_init_variant ScreenLoadUnload::GetCurrentState() const {
    screen_init_variant var;
    var.SetFsmBaseData(data);
    return var;
}

} // namespace od3d
