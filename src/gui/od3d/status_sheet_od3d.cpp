/// @file
#include "status_sheet_od3d.hpp"

#include "atelier_od3d.hpp"
#include "gesture_od3d.hpp"
#include "op_status_gui_od3d.hpp"
#include "screen_printing_od3d.hpp"
#include "spinner_od3d.hpp"
#include "widgets_od3d.hpp"

#include <algorithm>
#include <cstring>
#include <client_response_texts.hpp>
#include <gui.hpp>
#include <i18n.h>
#include <marlin_client.hpp>
#include <new>
#include <option/has_mmu2.h>
#include <option/has_toolchanger.h>
#include <optional>
#include <span>
#include <ScreenHandler.hpp>
#include <timing.h>
#include <tool_index.hpp>

namespace od3d {

namespace {
    using Kind = ui::Status::Kind;
    using op_status::Action;
    using op_status::Need;

    OperationSheet *sheet_open = nullptr; ///< construite dans la place de DialogHandler
    std::optional<uint16_t> dismissed_phase; ///< la question de cette phase a été refermée sans réponse
    bool steps = false; ///< montrer les étapes de l'opération en cours
    bool by_user = false; ///< demandées en touchant le bandeau
    bool hid = false; ///< masquées par l'utilisateur : « Précharger tout » ne les rouvre pas à chaque emplacement
    uint32_t ended_ms = 0; ///< fin de la dernière opération
    constexpr uint32_t chain_ms = 5'000; ///< plus court : la même série

    bool asks(uint16_t phase) {
        return op_status::need_of(PhasesLoadUnload(phase)) == Need::answer || op_status::calls_user(phase);
    }

    /// L'opération de l'atelier à relancer (« Réessayer »), s'il y en a une
    std::optional<atelier::Op> retry_op(const op_status::Failure &f) {
        if (f.slot == op_status::no_slot && f.action != Action::preload_all) {
            return std::nullopt;
        }
        switch (f.action) {
        case Action::load:
            return atelier::Op::load;
        case Action::unload:
            return atelier::Op::unload;
        case Action::preload:
            return atelier::Op::preload;
        case Action::preload_all: // BOB-4 : la série reprend à l'emplacement qui a échoué (atelier::run), pas depuis le 1
            return atelier::Op::preload_all;
        case Action::eject:
            return atelier::Op::eject;
        case Action::cut:
            return atelier::Op::cut;
        default:
            return std::nullopt; // pas une opération de l'atelier (changement d'outil, M600…)
        }
    }

    /// Pourquoi « Réessayer » est éteint (why_od3d.hpp), nullptr : il peut partir. Les règles de la fiche d'une bobine
    /// (spool_sheet_od3d.cpp) : sans MMU actif, M701 oublie l'emplacement et chauffe pour un chargement à la main (audit du
    /// 22/12, n° 58)
    const char *retry_off(atelier::Op op, uint8_t slot) {
        const bool nozzle = op == atelier::Op::load || op == atelier::Op::unload;
        if (!atelier::can_run()) {
            return ui::why::printing;
        }
        if (atelier::mmu_active()) {
            if (!nozzle && atelier::filament_in_nozzle()) {
                return ui::why::in_nozzle;
            }
        } else if (atelier::mmu_enabled()) {
            return ui::why::mmu;
        } else if (!nozzle || !(HAS_TOOLCHANGER() || slot == 0) || !VirtualToolIndex::from_raw(slot).is_enabled()) {
            return HAS_MMU2() ? ui::why::mmu_off : ui::why::other;
        }
        return atelier::machine_free() ? nullptr : ui::why::busy; // un assistant ou un G-code en cours : l'Atelier refuserait
    }

    /// Le texte de la feuille ; à la fin, pourquoi « Réessayer » est éteint (off, why_od3d.hpp)
    void write_failure(std::span<char> out, const char *off) {
        op_status::failure_text(out);
        const std::span<char> rest = out.subspan(strlen(out.data()));
        if (off && rest.size() > 2) {
            if (off == ui::why::printing) { // « Réessayer · après l'impression » : seul, « Indisponible » ne disait pas quoi
                StringViewUtf8Parameters<24> params;
                std::array<char, 24> retry;
                _("Retry").copyToRAM(retry);
                _("%s \xC2\xB7 after the print").formatted(params, retry.data()).copyToRAM(rest.data() + 1, rest.size() - 1);
            } else {
                _(off).copyToRAM(rest.data() + 1, rest.size() - 1);
            }
            std::ranges::replace(rest.subspan(1), '\n', ' '); // deux lignes dans l'en-tête, une ici
            rest[0] = '\n';
        }
    }

    /// La feuille de la dernière action échouée : « Échec : action », « Pendant : étape », le lien d'aide ;
    /// « Réessayer » (une opération de l'atelier), « Fermer » (l'échec est oublié). Bloquante, ouverte depuis le bandeau
    class FailureSheet final : public ui::Sheet {
    public:
        FailureSheet(StatusSheetModel &model, std::optional<atelier::Op> retry, uint8_t slot)
            : ui::Sheet(model.size, ui::paint<StatusSheetModel, draw_status_sheet>, &model)
            , model(model)
            , retry(retry)
            , slot(slot)
            , zones { { this, status_sheet_button(0, 2), 0 }, { this, status_sheet_button(1, 2), 1 } } {
            const uint8_t n = retry ? 2 : 1;
            uint8_t i = 0;
            if (retry) {
                model.buttons[i] = ui::tr(N_("Retry"));
                model.looks[i] = ui::Look::primary;
                update_retry();
                ++i;
            }
            close_tag = i;
            model.buttons[i] = ui::tr(N_("Close"));
            model.looks[i] = ui::Look::outline;
            model.count = n;
            zones[i].move(status_sheet_button(i, n));
            if (n < 2) {
                zones[1].enable(false);
                zones[1].Hide();
            }
            zones[model.enabled[0] ? 0 : close_tag].SetFocus();
        }

    protected:
        void windowEvent(window_t *sender, GUI_event_t event, void *param) override {
            if (event == GUI_event_t::LOOP && retry) {
                update_retry();
            }
            if (event == GUI_event_t::CHILD_CLICK) {
                const uint8_t tag = uint8_t(reinterpret_cast<uintptr_t>(param));
                if (tag == close_tag) {
                    op_status::dismiss_failure();
                } else if (const char *const off = retry_off(*retry, slot)) {
                    show_notice(_(off), true); // l'imprimante a changé depuis le dernier tour : la feuille reste
                    return;
                } else {
                    (void)atelier::run(*retry, slot); // l'échec s'efface quand elle réussit
                }
                close_dialog();
                return;
            }
            ui::Sheet::windowEvent(sender, event, param);
        }

        void draw() override {
            model.focus = focus(); // la cible ciblée, lue par la page au dessin
            ui::Sheet::draw();
        }

    private:
        /// « Réessayer » suit l'imprimante : le MMU qui a redémarré après l'échec répond quelques secondes plus tard
        void update_retry() {
            const char *const off = retry_off(*retry, slot);
            if (off != why) {
                why = off;
                write_failure(model.text, off);
                mark(ui::sheet_text(model.size));
            }
            model.enabled[0] = !off;
            zones[0].enable(!off, off); // repeinte si elle change
        }

        StatusSheetModel &model;
        std::optional<atelier::Op> retry;
        uint8_t slot;
        uint8_t close_tag = 0;
        const char *why = nullptr; ///< la raison écrite dans la feuille
        ui::Zone zones[2];
    };

} // namespace

void status_now(ui::Status &out) {
    const op_status::Sample &s = op_status::now();
    out.kind = Kind::none;
    out.percent = -1;
    out.opens = true;
    if (op_status::shows_pause()) {
        out.kind = Kind::ask;
    } else if (s.active) {
        out.kind = s.need == Need::fix ? Kind::failed : asks(s.phase) ? Kind::ask : Kind::busy;
        if (out.kind == Kind::busy) {
            out.percent = s.progress ? int8_t(std::min<uint8_t>(s.progress, 100)) : -1; // 0 : l'anneau tourne
        }
    } else if (op_status::failure().shown()) {
        out.kind = Kind::failed;
    }
    out.text = op_status::text();
    out.serial = op_status::serial();
}

void status_touched() {
    ui::Status st;
    status_now(st);
    if (op_status::shows_pause()) {
        open_print_tab(); // le bouton de reprise
    } else if (st.kind == Kind::ask) {
        dismissed_phase.reset(); // DialogHandler la rouvre au tour suivant
    } else if (st.kind == Kind::busy) {
        steps = by_user = true; // de même
        hid = false;
    } else if (st.kind == Kind::failed && !op_status::now().active) {
        const op_status::Failure &f = op_status::failure();
        const auto retry = retry_op(f);
        StatusSheetModel model;
        model.tone = style::Tone::danger;
        std::array<char, 32> action;
        op_status::action_text(action, f.action, f.slot);
        StringViewUtf8Parameters<32> params;
        _("%s failed").formatted(params, action.data()).copyToRAM(model.title);
        const char *const off = retry ? retry_off(*retry, f.slot) : nullptr;
        write_failure(model.text, off);
        model.fit();
        FailureSheet sheet(model, retry, f.slot);
        loop_until_closed_or_fsm(); // fermée aussi si une machine à états de Prusa passe au-dessus
    }
}

// ---- Feuille de l'opération ----

namespace {

    /// Une étape : ce qu'elle fait, et ce que devient l'appui sur « Arrêter » (les mots du bandeau) ; pas « Annuler », qui ferme
    /// ailleurs sans rien faire
    StatusSheetModel step_model(uint16_t phase) {
        const op_status::Sample &s = op_status::now();
        StatusSheetModel m;
        m.busy = true;
        m.percent = s.progress ? int8_t(std::min<uint8_t>(s.progress, 100)) : int8_t(-1);
        op_status::action_text(m.title, s.action, s.slot);
        const char *text = s.cancelling ? N_("Stopping...") : s.refused ? N_("Can't stop this step")
            : s.ending_purge                                            ? N_("Ending purge...")
                                                                        : op_status::instruction_text(phase);
        if (text) {
            _(text).copyToRAM(m.text);
        }
        m.buttons[0] = ui::tr(op_status::cancel_is_purge() ? N_("Stop purging") : N_("Stop"));
        m.looks[0] = ui::Look::outline;
        m.enabled[0] = op_status::can_cancel();
        m.buttons[1] = ui::tr(N_("Hide"));
        m.looks[1] = ui::Look::raised;
        m.count = 2;
        return m;
    }

    /// Une question de Prusa : sa consigne, et ses réponses dans leur ordre
    StatusSheetModel question_model(uint16_t phase, std::array<Response, 3> &responses) {
        const op_status::Sample &s = op_status::now();
        StatusSheetModel m;
        op_status::action_text(m.title, s.action, s.slot);
        if (const char *t = op_status::instruction_text(phase)) {
            _(t).copyToRAM(m.text);
        }
        const PhaseResponses &available = ClientResponses::get_available_responses(FSMAndPhase(PhasesLoadUnload(phase)));
        bool primary_used = false;
        for (const Response r : available) {
            if (r == Response::_none || m.count == responses.size()) {
                continue;
            }
            const uint8_t n = m.count++;
            responses[n] = r;
            if (r == Response::Stop) {
                m.buttons[n] = ui::tr(N_("Stop"));
                m.looks[n] = ui::Look::outline;
            } else {
                m.buttons[n] = ui::tr(op_status::response_text(r, phase));
                m.looks[n] = primary_used ? ui::Look::raised : ui::Look::primary;
                primary_used = true;
            }
        }
        if (m.count == 0) {
            // Prusa attend sans réponse possible (« Assurez-vous que le filament est inséré ») : la consigne, et « Fermer »
            m.buttons[0] = ui::tr(N_("Close"));
            m.looks[0] = ui::Look::outline;
            m.count = 1;
        }
        return m;
    }

} // namespace

OperationSheet::OperationSheet(uint16_t phase, bool on_cancel)
    : ui::Sheet(ui::SheetSize::small, ui::paint<StatusSheetModel, draw_status_sheet>, &model)
    , phase(phase)
    , serial(op_status::serial())
    , zones { { this, status_sheet_button(0, 1), 0 }, { this, status_sheet_button(1, 2), 1 }, { this, status_sheet_button(2, 3), 2 } } {
    show(read());
    zones[default_button(on_cancel)].SetFocus();
}

StatusSheetModel OperationSheet::read() {
    StatusSheetModel m = asks(phase) ? question_model(phase, responses) : step_model(phase);
    if (answered_ms) {
        m.enabled.fill(false);
    }
    return m;
}

uint8_t OperationSheet::default_button(bool on_cancel) const {
    if (model.busy) {
        return on_cancel && model.enabled[0] ? 0 : 1;
    }
    for (uint8_t i = 0; i < model.count; ++i) {
        if (responses[i] != Response::Stop) {
            return i;
        }
    }
    return 0;
}

void OperationSheet::take_focus() {
    zones[default_button(false)].SetFocus();
}

void OperationSheet::show(const StatusSheetModel &next) {
    constexpr ui::SheetSize size = ui::SheetSize::small;
    if (next.busy != model.busy || next.count != model.count) {
        mark(GetRect()); // une question après une étape, ou l'inverse
    } else {
        if (next.title != model.title || next.percent != model.percent) {
            mark(ui::sheet_title(size));
        }
        if (next.text != model.text || next.percent != model.percent) {
            mark(ui::sheet_text(size));
            mark(ui::sheet_mark(size));
        }
        for (uint8_t i = 0; i < next.count; ++i) {
            if (!(next.buttons[i] == model.buttons[i]) || next.looks[i] != model.looks[i] || next.enabled[i] != model.enabled[i]) {
                mark(style::with_ring(status_sheet_button(i, next.count)));
            }
        }
    }
    const uint8_t spin = model.spin;
    model = next;
    model.spin = spin;
    // Pourquoi « Arrêter » est éteint (audit du 22/12, n° 144) ; une fois l'arrêt demandé, le texte de la feuille le dit
    const op_status::Sample &s = op_status::now();
    const char *const why = s.cancelling || s.ending_purge ? nullptr : ui::why::no_cancel;
    for (uint8_t i = 0; i < std::size(zones); ++i) {
        const bool used = i < model.count;
        if (used) {
            zones[i].Show();
            zones[i].move(status_sheet_button(i, model.count));
        }
        zones[i].enable(used && (model.enabled[i] || answered_ms), why); // éteinte, elle passe le focus à l'autre ; répondu : le focus reste
        if (!used) {
            zones[i].Hide();
        }
    }
}

void OperationSheet::set_phase(uint16_t next) {
    const bool was_step = model.busy;
    phase = next;
    responses = {};
    answered_ms = 0;
    serial = op_status::serial();
    show(read());
    if (!model.busy) {
        asked_ms = ticks_ms();
        gesture::screen_epoch.changed(); // un toucher posé avant ne vise pas cette question (audit du 25/12, B14)
    }
    if (!model.busy || !was_step) {
        zones[default_button(false)].SetFocus(); // une question : sa première réponse qui n'est pas « Stop »
    }
}

void OperationSheet::on_dismiss() {
    dismissed = true; // détruite par DialogHandler au tour suivant : pas dans ses propres événements
}

void OperationSheet::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP) {
        const bool unanswered = answered_ms && ticks_diff(ticks_ms(), answered_ms) >= 3000; // Prusa n'a pas bougé : les boutons se rallument
        if (op_status::serial() != serial || unanswered) {
            // op_status suit la machine à 50 ms près : le nom de l'action, l'avancement, « Arrêt... »
            serial = op_status::serial();
            answered_ms = unanswered ? 0 : answered_ms;
            show(read());
        }
        if (const uint32_t now = ticks_ms(); model.busy && model.percent < 0 && ticks_diff(now, spin_ms) >= 100) {
            spin_ms = now;
            model.spin = spinner::step_at(now);
            mark(ui::sheet_mark(ui::SheetSize::small));
        }
    }
    if (event == GUI_event_t::CHILD_CLICK) {
        const uint8_t tag = uint8_t(reinterpret_cast<uintptr_t>(param));
        if (!model.busy && asked_ms && ticks_diff(ticks_ms(), asked_ms) < 400) {
            return; // le doigt visait l'étape : « Arrêter » serait devenu « Oui, continuer » (B14 ; même garde que le guide du stylo)
        }
        if (model.busy && tag == 0) {
            op_status::cancel(); // la feuille reste : « Arrêt... » jusqu'à la fin
        } else if (!model.busy && tag < model.count && responses[tag] != Response::_none) {
            if (!answered_ms) {
                op_status::respond(responses[tag]); // la feuille suit quand Prusa passe à la phase suivante
                answered_ms = ticks_ms() | 1;
                show(read()); // l'appui se voit
            }
        } else {
            on_dismiss(); // « Masquer », « Fermer »
        }
        return;
    }
    ui::Sheet::windowEvent(sender, event, param);
}

void OperationSheet::draw() {
    model.focus = focus(); // la cible ciblée, lue par la page au dessin
    ui::Sheet::draw();
}

namespace operation {

    void begin(bool ours) {
        if (!ours || ticks_diff(ticks_ms(), ended_ms) >= int32_t(chain_ms)) {
            hid = false;
        }
        steps = ours && !hid && !marlin_client::is_printing();
        by_user = false;
    }

    void after_error() {
        steps = steps || !marlin_client::is_printing();
        by_user = false;
        close();
    }

    void follow(uint8_t *place, uint16_t phase) {
        if (sheet_open && sheet_open->dismissed) {
            if (asks(sheet_open->phase)) {
                dismissed_phase = sheet_open->phase;
            } else {
                steps = false;
                hid = true;
            }
            close();
        }
        if (dismissed_phase && *dismissed_phase != phase) {
            dismissed_phase.reset();
        }
        // Refermée sans réponse, une question reste dans le bandeau ; sur un écran sans notre en-tête, elle revient
        if (asks(phase) ? dismissed_phase && header_shown() : !steps) {
            close();
            return;
        }
        if (gui_get_nesting()) {
            return; // sous une fenêtre bloquante : à sa fermeture
        }
        if (!sheet_open) {
            dismissed_phase.reset();
            Screens::Access()->Draw(); // une liste à moitié couverte par la feuille n'est plus peinte : la peindre avant
            sheet_open = ::new (place) OperationSheet(phase, by_user);
            return;
        }
        if (sheet_open->phase != phase) {
            sheet_open->set_phase(phase);
        }
        if (!sheet_open->GetParent()) {
            // Son écran a été fermé (onglet, fin d'impression) : comme DialogHandler pour ses dialogues, sur le nouvel écran
            screen_t *screen = Screens::Access()->Get();
            sheet_open->SetParent(screen);
            screen->RegisterSubWin(*sheet_open);
            sheet_open->take_focus();
        }
    }

    bool shown() {
        return sheet_open;
    }

    void close() {
        if (sheet_open) {
            sheet_open->~OperationSheet();
            sheet_open = nullptr;
        }
    }

    void end() {
        close();
        ended_ms = ticks_ms();
    }

} // namespace operation

} // namespace od3d
