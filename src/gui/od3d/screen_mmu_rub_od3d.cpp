/// @file
#include "screen_mmu_rub_od3d.hpp"
#include "accelerometer_guide_od3d.hpp" // measure_running
#include "screen_calib_assistant_od3d.hpp" // calibration_assistant_active
#include "screen_mmu_od3d.hpp" // open_slot_pick
#include "screen_mmu_speed_od3d.hpp"
#include "menu_od3d.hpp"

#include <algorithm>
#include <array>
#include <common/marlin_vars.hpp>
#include <cstdio>
#include <cstring>
#include <span>
#include <feature/od3d/mmu_rub_od3d.hpp>
#include <feature/od3d/mmu_speed_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <window_msgbox.hpp>

namespace od3d {

namespace {

    namespace mr = mmu_rub;

    using Tag = MmuRubModel::Tag;
    using View = MmuRubModel::View;
    static_assert(std::tuple_size_v<decltype(MmuRubModel::phases)> == mr::timed, "une ligne par phase chronométrée");

    constexpr std::array<uint8_t, 3> cycle_choices { 10, mr::default_cycles, 50 };
    uint8_t chosen_slot = 0; ///< dernier choix, mis en avant au retour ; gardé tant que l'imprimante reste allumée
    uint8_t chosen_cycles = mr::default_cycles;
    /// M2007 envoyé par le choix de la bobine (un rappel sans écran), pas encore commencé
    bool pending = false;
    uint16_t revision_at_request = 0;

    /// Texte traduit au format printf, écrit dans out
    template <class... Args>
    void put(std::span<char> out, const char *msgid, Args... args) {
        char fmt[160];
        _(msgid).copyToRAM(fmt, sizeof(fmt));
        snprintf(out.data(), out.size(), fmt, args...);
    }

    const char *phase_text(mr::Phase phase) {
        switch (phase) {
        case mr::Phase::selector:
            return N_("Into the selector");
        case mr::Phase::extruder:
            return N_("Arriving at the extruder");
        case mr::Phase::unload:
            return N_("Back to the MMU");
        case mr::Phase::tube:
            return N_("Through the tube");
        case mr::Phase::other:
            break;
        }
        return N_("Pressure roller or extruder"); // relecture M7 : galet, recul, poussée de l'extrudeur, attente
    }

    const char *verdict_text(mr::Verdict verdict) {
        switch (verdict) {
        case mr::Verdict::error:
            return N_("The MMU had an error.");
        case mr::Verdict::slip_load:
            return N_("The filament slips on the way in.");
        case mr::Verdict::slip_unload:
            return N_("The filament slips on the way back.");
        case mr::Verdict::retries:
            return N_("The MMU had to retry.");
        case mr::Verdict::regular:
            return N_("Regular cycles."); // C3 : ce qui est mesuré, pas « rien d'anormal »
        case mr::Verdict::too_few:
            break;
        }
        return N_("Too few cycles to judge.");
    }

    style::Tone verdict_tone(mr::Verdict verdict) {
        switch (verdict) {
        case mr::Verdict::error:
            return style::Tone::danger;
        case mr::Verdict::regular:
            return style::Tone::ok;
        case mr::Verdict::too_few:
            return style::Tone::neutral;
        default:
            return style::Tone::warning;
        }
    }

    /// Un refus dit en clair, avec ce qu'il faut faire ; nullptr pour un autre résultat
    const char *refusal_text(mr::Result result) {
        switch (result) {
        case mr::Result::refused_printing:
            return N_("Not while printing.");
        case mr::Result::refused_mmu:
            // Relecture (Textes) : activé mais en reconnexion, il ne faut pas le couper puis le rallumer
            return atelier::mmu_enabled() ? N_("Wait until the MMU is ready.") : N_("Enable the MMU in MMU settings.");
        case mr::Result::refused_sensor:
            return N_("Toolhead sensor off or faulty. Check it in Settings > Filament.");
        case mr::Result::refused_extruder:
            return N_("Filament in the extruder. Unload it first.");
        case mr::Result::refused_selector:
            return N_("Filament in the selector. Unload it first.");
        default:
            return nullptr;
        }
    }

    /// Choix d'une bobine : le test démarre ; file pleine, le choix reste ouvert (UI-35)
    bool start_with(uint8_t slot) {
        chosen_slot = slot;
        char gcode[24];
        snprintf(gcode, sizeof(gcode), "M2007 P%u N%u", unsigned(slot), unsigned(chosen_cycles));
        const uint16_t before = mr::revision();
        if (!try_gcode(gcode)) {
            return false;
        }
        revision_at_request = before;
        pending = true;
        return true;
    }

} // namespace

ScreenMmuRub::ScreenMmuRub()
    : ScreenMmuRub(std::make_index_sequence<MmuRubModel::tag_count>()) {}

template <size_t... I>
ScreenMmuRub::ScreenMmuRub(std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<MmuRubModel, draw_mmu_rub>, &model, &model.chrome, style::page_area)
    , header(this, _("Rub test"), true)
    , zones { ui::Zone(this, mmu_rub_page::target(I), I)... }
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant le test
    model.enabled.fill(true);
    show_cycles();
    show_speed();
    update();
    if (!shown_running) {
        zones[Tag::tag_action].SetFocus();
    }
}

void ScreenMmuRub::enable(uint8_t tag, bool on, const char *reason) {
    model.enabled[tag] = on;
    zones[tag].enable(on, reason); // repeinte si elle change ; inactive, elle passe le focus
}

void ScreenMmuRub::show_cycles() {
    // M7 : la durée à côté du nombre, d'après la durée d'un cycle mesurée par N4
    put(model.cycles, N_("%d cycles (~%d min)"), int(chosen_cycles), int(mr::minutes(chosen_cycles, mmu_speed::saved())));
    mark(style::with_ring(mmu_rub_page::target(Tag::tag_cycles)));
}

void ScreenMmuRub::show() {
    const mr::Measurement &m = mr::last();
    const bool running = mr::is_running();
    model.view = running ? View::during : (m.done && !pending ? View::after : View::before);
    model.note_tone = style::Tone::neutral;
    const bool speed = model.speed;
    model.speed = false;
    const auto note = [&](const char *msgid, style::Tone tone = style::Tone::neutral) {
        _(msgid).copyToRAM(model.note.data(), model.note.size());
        model.note_tone = tone;
    };
    const char *refused = refusal_text(m.result);

    switch (model.view) {
    case View::during:
        put(model.cycle, N_("Cycle %d/%d"), std::min(m.done + 1, int(m.cycles)), int(m.cycles));
        model.phase = ui::tr(phase_text(m.phase));
        put(model.left, N_("~%d min left"), int(mr::minutes(uint8_t(std::max(1, int(m.cycles) - int(m.done))), mmu_speed::saved())));
        if (m.marks.presses) {
            put(model.heard, N_("Rubbing noted: %d"), int(m.marks.presses)); // M4 : chaque appui se voit, même au-delà de 32
        } else {
            model.heard[0] = '\0';
        }
        // C7 : l'appui sur « Annuler » se voit tout de suite ; B1 : le 1er cycle n'est pas chronométré
        note(mr::stopping() ? N_("Stop asked: end of the current cycle.")
                : m.done == 0 ? N_("The 1st cycle places the selector: it is not timed.")
                              : N_("Cancel stops at the end of this cycle."));
        break;

    case View::after: {
        const mr::Report &r = m.report;
        put(model.counts, N_("Cycles %d/%d, errors %d, retries %d"), int(m.done), int(m.cycles), int(m.errors), int(m.retries));
        put(model.slot, N_("Slot %d"), m.slot + 1); // M10 ; « Emplacement », le mot de la fiche d'une bobine
        // C5 : un test arrêté parce que le filament n'est pas revenu, ou par un refus en route, le dit en alerte ; N5 : un
        // refus après le dernier cycle garde le verdict, il est dans la note
        if (m.result == mr::Result::not_back) {
            model.verdict = ui::tr(N_("Filament did not return to the MMU."));
            model.tone = style::Tone::warning;
        } else if (m.interrupted()) {
            model.verdict = ui::tr(N_("Test interrupted."));
            model.tone = style::Tone::warning;
        } else {
            model.verdict = ui::tr(verdict_text(r.verdict));
            model.tone = verdict_tone(r.verdict);
        }
        for (uint8_t p = 0; p < mr::timed; ++p) {
            MmuRubModel::PhaseLine &line = model.phases[p];
            const mr::PhaseStats &s = r.stats[p];
            line.name = ui::tr(phase_text(mr::Phase(p)));
            line.irregular = r.measured >= mr::judged_from && s.irregular; // jugée comme le verdict
            if (r.measured) {
                snprintf(line.range.data(), line.range.size(), "%.1f-%.1f s", s.min / 1000.0, s.max / 1000.0);
            } else {
                strlcpy(line.range.data(), "--", line.range.size());
            }
        }
        if (m.marks.kept) {
            char where[48];
            _(phase_text(r.most_marked)).copyToRAM(where, sizeof(where));
            put(model.rubs, N_("Rubbing heard: %d\nMostly: %s"), int(m.marks.presses), where);
        } else {
            put(model.rubs, N_("Rubbing heard: %d"), 0);
        }
        // La note : d'abord ce qu'il faut faire
        if (m.result == mr::Result::not_back) {
            put(model.note, N_("After cycle %d, the filament did not come back to the MMU. Unload it."), int(m.done));
            model.note_tone = style::Tone::warning;
        } else if (refused) {
            note(refused, style::Tone::warning);
        } else if (r.advise_prusa_speed) {
            put(model.note, N_("Advice: set %d mm/s (Prusa) again in Pulley speed."), int(mmu_speed::prusa_speed));
            model.note_tone = style::Tone::warning;
            model.speed = true;
        } else if (m.done >= 25) {
            // C6 : le même bout de filament est passé à chaque cycle dans les engrenages et sous la poulie
            note(N_("If the next load of this spool fails, cut 10 cm off the end."));
        } else {
            note(m.result == mr::Result::stopped ? N_("Stopped. The filament is back in the MMU.")
                    : m.result == mr::Result::error ? N_("Test stopped at the first error.")
                                                    : N_("Test finished."));
        }
        break;
    }

    case View::before:
        if (pending) {
            note(mr::stopping() ? N_("Stop asked: end of the current cycle.") : N_("Starting..."));
        } else if (refused) {
            note(refused, style::Tone::warning);
        } else if (m.result == mr::Result::stopped) {
            note(N_("Stopped. The filament is back in the MMU."));
        } else {
            note(N_("Press Start, then choose the spool."));
        }
        break;
    }
    if (model.speed != speed) {
        show_speed();
    }
}

void ScreenMmuRub::show_speed() {
    ui::Zone &zone = zones[Tag::tag_speed];
    if (model.speed) {
        zone.Show();
    } else {
        if (zone.IsFocused()) {
            zones[Tag::tag_action].SetFocus();
        }
        zone.Hide();
    }
    mark(style::with_ring(mmu_rub_page::target(Tag::tag_speed)));
}

void ScreenMmuRub::update() {
    const bool running = mr::is_running();
    const uint16_t revision = mr::revision();
    if (pending && (running || revision != revision_at_request)) {
        pending = false;
    }
    const bool busy = running || pending;
    const bool stopping = busy && mr::stopping();
    if (revision != shown_revision || busy != shown_busy || stopping != shown_stopping) {
        const View view = model.view;
        shown_revision = revision;
        show();
        if (model.view == View::during && view == View::during && busy == shown_busy) {
            mark(mmu_rub_page::status); // le cycle, la phase, les appuis notés
            mark(layout::note(MmuRubModel::note_lines)); // l'arrêt demandé, le 1er cycle
        } else {
            mark(mmu_rub_page::body);
            mark(layout::note(MmuRubModel::note_lines));
        }
        if (busy != shown_busy) {
            shown_busy = busy;
            model.busy = busy; // « Annuler » pendant le test, « Démarrer » sinon
            mark(style::with_ring(mmu_rub_page::target(Tag::tag_action)));
        }
        shown_stopping = stopping;
    }
    const bool printing = marlin_client::is_printing();
    enable(Tag::tag_rub, running, ui::why::test_first);
    // C7 : un arrêt demandé ne se renvoie pas. NAV-1 : « Annuler » est alors grisé mais garde la molette (son clic n'agit
    // pas) ; éteint, il passait le focus à « J'entends frotter », dont le clic noterait un frottement
    // Ni derrière une autre mesure, ni pendant que l'assistant attend (audit du 22/12, n° 3)
    const bool taken = measure_running() || calibration_assistant_active();
    const bool action_on = busy ? !stopping : !printing && !taken;
    if (model.enabled[Tag::tag_action] != action_on) {
        model.enabled[Tag::tag_action] = action_on;
        mark(style::with_ring(mmu_rub_page::target(Tag::tag_action)));
    }
    zones[Tag::tag_action].enable(busy || action_on, printing ? ui::why::printing : ui::why::busy);
    enable(Tag::tag_cycles, !busy && !printing, busy ? ui::why::measuring : ui::why::printing);
    if (running && !shown_running) {
        zones[Tag::tag_rub].SetFocus(); // le gros bouton sous la molette : un clic, un frottement noté
    } else if (!running && shown_running && model.enabled[Tag::tag_cycles]) {
        zones[Tag::tag_cycles].SetFocus(); // M5 : pas « Démarrer », qu'un clic de trop relancerait
    }
    shown_running = running;
}

void ScreenMmuRub::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::CHILD_CLICK: {
        const uint8_t tag = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        if (tag == Tag::tag_rub) {
            mr::mark();
        } else if (tag == Tag::tag_action) {
            if (!model.enabled[Tag::tag_action]) {
                // grisé (arrêt déjà demandé) : rien
            } else if (model.busy) { // le clic fait ce que dit le libellé affiché : « Annuler » devenu « Démarrer » ne relance rien
                if (mr::is_running() || pending) {
                    mr::request_stop(); // entre deux cycles
                }
            } else if (marlin_client::is_printing()) {
                MsgBoxWarning(_("Not while printing."), Responses_Ok);
            } else if (marlin_vars().is_processing.get() || calibration_assistant_active()) { // CALIB-9 : derrière un G-code long, le test partirait seul plus tard
                MsgBoxWarning(_("Printer is busy. Please try repeating the action later."), Responses_Ok);
            } else {
                // Titre court : l'en-tête n'en montre que 16 caractères (heure sur 12 h)
                open_slot_pick(_("Which spool?"), _("Spool preloaded in the MMU"), chosen_slot, start_with);
            }
        } else if (tag == Tag::tag_speed) {
            open_screen<ScreenMmuSpeed>();
            return;
        } else if (tag == Tag::tag_cycles) {
            const size_t i = size_t(std::ranges::find(cycle_choices, chosen_cycles) - cycle_choices.begin());
            chosen_cycles = cycle_choices[(i + 1) % cycle_choices.size()];
            show_cycles();
        }
        update();
        return;
    }

    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

// ---- Atelier › Réglages du MMU ----

MI_MMU_RUB::MI_MMU_RUB()
    : IWindowMenuItem(_("Rub test\nFinds where the filament rubs"), &img::selftest_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_MMU_RUB::click(IWindowMenu &) {
    open_screen<ScreenMmuRub>();
}

} // namespace od3d
