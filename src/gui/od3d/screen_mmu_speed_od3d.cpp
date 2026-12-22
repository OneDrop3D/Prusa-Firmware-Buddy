/// @file
#include "screen_mmu_speed_od3d.hpp"
#include "accelerometer_guide_od3d.hpp" // measure_running
#include "atelier_od3d.hpp" // mmu_enabled
#include "confirm_od3d.hpp"
#include "screen_calib_assistant_od3d.hpp" // confirm_stop_measure
#include "screen_mmu_od3d.hpp" // open_slot_pick
#include "menu_od3d.hpp"

#include <common/marlin_vars.hpp>
#include <cstdio>
#include <cstring>
#include <span>
#include <feature/od3d/tip_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <window_msgbox.hpp>

namespace od3d {

namespace {

    namespace ms = mmu_speed;

    using Tag = MmuSpeedModel::Tag;
    static_assert(ms::cycles <= MmuSpeedModel::max_cycles, "une colonne par cycle");

    uint8_t chosen_slot = 0; ///< gardé tant que l'imprimante reste allumée

    /// MMU-16 : les cartes « Quelle bobine ? », comme le frottement et le tube (le défilement appui par appui, abandonné)
    bool pick_slot(uint8_t slot) {
        chosen_slot = slot;
        return true;
    }

    /// Texte traduit au format printf, écrit dans out
    template <class... Args>
    void put(std::span<char> out, const char *msgid, Args... args) {
        char fmt[96];
        _(msgid).copyToRAM(fmt, sizeof(fmt));
        snprintf(out.data(), out.size(), fmt, args...);
    }

    /// MMU-11 : le palier d'après celui de Prusa est passé, mais la marge d'un palier garde celui de Prusa (ms::choose)
    bool margin_kept() {
        const ms::Measurement &m = ms::last();
        return m.result == ms::Result::saved && m.speed <= ms::prusa_speed && m.passed[1];
    }

} // namespace

const char *mmu_speed_result_text(mmu_speed::Result result) {
    switch (result) {
    case ms::Result::none:
    case ms::Result::running:
    case ms::Result::saved:
        return nullptr;
    case ms::Result::stopped:
        return N_("Stopped: speed unchanged.");
    case ms::Result::refused_printing:
        return N_("Not while printing.");
    // Les refus du test de frottement, avec ce qu'il faut faire (audit du 22/12, n° 94)
    case ms::Result::refused_mmu:
        return atelier::mmu_enabled() ? N_("Wait until the MMU is ready.") : N_("Enable the MMU in MMU settings.");
    case ms::Result::refused_sensor:
        return N_("Toolhead sensor off or faulty. Check it in Settings > Filament.");
    case ms::Result::refused_extruder:
        return N_("Filament in the extruder. Unload it first.");
    case ms::Result::refused_selector:
        return N_("Filament in the selector. Unload it first.");
    case ms::Result::failed:
        return N_("Error at Prusa speed: speed unchanged. Is the spool preloaded?");
    case ms::Result::failed_check:
        return N_("Error at the kept speed: back to Prusa speed.");
    }
    return nullptr;
}

// ---- Écran ----

ScreenMmuSpeed::ScreenMmuSpeed()
    : ScreenMmuSpeed(std::make_index_sequence<3>()) {}

template <size_t... I>
ScreenMmuSpeed::ScreenMmuSpeed(std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<MmuSpeedModel, draw_mmu_speed>, &model, &model.chrome, style::page_area)
    , header(this, _("Pulley speed"), true)
    , zones { ui::Zone(this, layout::footer_button(I), I)... }
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant la mesure
    model.enabled.fill(true);
    show_slot();
    update();
    zones[Tag::tag_action].SetFocus();
}

void ScreenMmuSpeed::enable(uint8_t tag, bool on, const char *reason) {
    model.enabled[tag] = on;
    zones[tag].enable(on, reason); // repeinte si elle change ; inactive, elle passe le focus
}

void ScreenMmuSpeed::show_slot() {
    StringViewUtf8Parameters<4> params;
    _("Slot %i").formatted(params, chosen_slot + 1).copyToRAM(model.slot);
    mark(style::with_ring(layout::footer_button(Tag::tag_slot)));
}

void ScreenMmuSpeed::show_values() {
    const ms::Saved s = ms::saved();
    put(model.prusa, N_("Prusa %d mm/s"), int(ms::prusa_speed));
    snprintf(model.speed.data(), model.speed.size(), "%d mm/s", int(ms::speed_of(s)));
    model.faster = s.speed > ms::prusa_speed;
    // Gain mesuré : durée d'un cycle chargement + déchargement à la vitesse de Prusa, puis à la vitesse gardée
    if (s.speed > ms::prusa_speed && s.cycle_ds && s.cycle_ds < s.prusa_ds) {
        put(model.gain, N_("Measured gain: %.1f s per change"), (int(s.prusa_ds) - int(s.cycle_ds)) / 10.0);
    } else if (s.speed > ms::prusa_speed && s.prusa_ds && s.cycle_ds) {
        put(model.gain, N_("Each change %+.1f s (measured)"), (int(s.cycle_ds) - int(s.prusa_ds)) / 10.0);
    } else {
        _(!s.prusa_ds ? N_("Not measured: Prusa speed") : ms::last().result != ms::Result::saved ? N_("Prusa speed kept") : margin_kept() ? N_("Prusa speed (margin)") : N_("No faster speed passed")).copyToRAM(model.gain);
    }

    const ms::Measurement &m = ms::last();
    const bool running = ms::is_running();
    model.cycles = ms::cycles;
    for (uint8_t i = 0; i < ms::cycles; ++i) {
        std::array<char, 6> &level = model.level[i];
        if (i < ms::levels.size()) {
            snprintf(level.data(), level.size(), "%d", int(ms::levels[i]));
        } else if (m.speed) { // vérification à la vitesse gardée
            snprintf(level.data(), level.size(), "%d", int(m.speed));
        } else {
            strlcpy(level.data(), "--", level.size()); // pas encore choisie (audit du 22/12, n° 92)
        }
        std::array<char, 8> &time = model.time[i];
        if (m.ds[i]) {
            snprintf(time.data(), time.size(), "%.1f", m.ds[i] / 10.0);
            model.cycle[i] = m.passed[i] ? MmuSpeedModel::Cycle::passed : MmuSpeedModel::Cycle::failed;
        } else if (running && m.step == i) {
            strlcpy(time.data(), "...", time.size());
            model.cycle[i] = MmuSpeedModel::Cycle::running;
        } else {
            strlcpy(time.data(), "--", time.size());
            model.cycle[i] = MmuSpeedModel::Cycle::none;
        }
    }
    mark(mmu_speed_page::speed);
    mark(mmu_speed_page::levels);
}

void ScreenMmuSpeed::show_info() {
    const ms::Measurement &m = ms::last();
    std::array<char, 192> &info_text = model.note;
    const auto text = [&](const char *msgid) {
        _(msgid).copyToRAM(info_text.data(), info_text.size());
    };
    model.tone = style::Tone::neutral;
    if (!pending && !ms::is_running()) {
        switch (m.result) {
        case ms::Result::saved:
            model.tone = style::Tone::ok;
            break;
        case ms::Result::failed:
        case ms::Result::failed_check:
            model.tone = style::Tone::danger;
            break;
        case ms::Result::refused_printing:
        case ms::Result::refused_mmu:
        case ms::Result::refused_sensor:
        case ms::Result::refused_extruder:
        case ms::Result::refused_selector:
            model.tone = style::Tone::warning;
            break;
        case ms::Result::none:
        case ms::Result::running:
        case ms::Result::stopped:
            break;
        }
    }
    if (pending) {
        text(N_("Starting..."));
    } else if (ms::is_running()) {
        if (m.step < ms::levels.size()) {
            put(info_text, N_("Test %d of %d, at %d mm/s. Cancel stops after this one."), m.step + 1, int(ms::levels.size()), int(ms::levels[m.step]));
        } else {
            put(info_text, N_("Checking %d mm/s..."), int(m.speed));
        }
    } else {
        if (const char *why = mmu_speed_result_text(m.result)) {
            text(why);
        } else if (m.result != ms::Result::saved) {
            text(N_("Preload the spool first. The MMU speeds up, then keeps the fastest speed without error, minus one step (~4 min)."));
        } else if (m.speed > ms::prusa_speed) {
            put(info_text, N_("Saved: %d mm/s, sent to the MMU at each start."), int(m.speed));
        } else if (margin_kept()) {
            put(info_text, N_("%d mm/s passed, but one level of safety margin keeps the Prusa speed."), int(ms::levels[1]));
        } else {
            text(N_("No faster speed passed without error: Prusa speed kept."));
        }
    }
    text::wrap(info_text.data(), measure::note_columns);
    mark(layout::note(MmuSpeedModel::note_lines));
}

void ScreenMmuSpeed::update() {
    const bool running = ms::is_running();
    const uint16_t revision = ms::revision();
    if (pending && (running || revision != revision_at_request)) {
        pending = false;
    }
    const bool busy = running || pending;
    const ms::Saved s = ms::saved();
    if (revision != shown_revision || busy != shown_busy || !(s == shown_saved)) {
        shown_revision = revision;
        shown_saved = s;
        show_values();
        show_info();
        if (busy != shown_busy) {
            shown_busy = busy;
            model.busy = busy; // « Annuler » pendant la mesure, « Lancer » sinon
            mark(style::with_ring(layout::footer_button(Tag::tag_action)));
        }
    }
    const bool can_edit = !busy && !marlin_client::is_printing();
    // Pas derrière une autre mesure ni l'assistant qui attend : M2002 partirait et sa série attendrait (audit du 22/12, n° 3)
    const bool taken = measure_running() || calibration_assistant_active();
    enable(Tag::tag_action, busy || (!marlin_client::is_printing() && !taken), marlin_client::is_printing() ? ui::why::printing : ui::why::busy);
    enable(Tag::tag_slot, can_edit, why_off(busy));
    enable(Tag::tag_prusa, can_edit && s.speed && s.speed != ms::prusa_speed, why_off(busy, ui::why::prusa_already));
}

void ScreenMmuSpeed::start() {
    if (marlin_client::is_printing()) {
        MsgBoxWarning(_("Not while printing."), Responses_Ok);
        return;
    }
    if (marlin_vars().is_processing.get() || calibration_assistant_active()) { // CALIB-9 : derrière un G-code long, la mesure partirait seule plus tard
        MsgBoxWarning(_("Printer is busy. Please try repeating the action later."), Responses_Ok);
        return;
    }
    StringViewUtf8Parameters<4> params;
    const string_view_utf8 question = _("Start the measurement?\nPreload the spool of slot %d first. The MMU loads it to the extruder and unloads it, up to 7 times, faster each time.").formatted(params, chosen_slot + 1);
    if (!confirm(question, style::Tone::neutral, ui::tr(N_("Start")), ui::tr(N_("Not now")))) {
        return;
    }
    char gcode[16];
    snprintf(gcode, sizeof(gcode), "M2002 P%u", unsigned(chosen_slot));
    const uint16_t before = ms::revision();
    if (marlin_client::gcode_try(gcode) == marlin_client::GcodeTryResult::Submitted) {
        revision_at_request = before;
        pending = true;
    }
}

void ScreenMmuSpeed::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::CHILD_CLICK: {
        const uint8_t tag = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        if (tag == Tag::tag_action) {
            if (ms::is_running() || pending) {
                if (confirm_stop_measure()) { // pendant une série de l'assistant : il passe à la suivante
                    ms::request_stop();
                }
            } else {
                start();
            }
        } else if (tag == Tag::tag_slot) {
            open_slot_pick(_("Which spool?"), _("Spool preloaded in the MMU"), chosen_slot, pick_slot); // l'écran revient recréé
            return;
        } else if (tag == Tag::tag_prusa) {
            // La vitesse vaut pour tout le MMU, pas pour la bobine choisie (audit du 22/12, n° 42)
            if (confirm(_("Go back to Prusa's speed?\nThe measured speed will be lost."), style::Tone::danger, ui::tr(N_("Prusa speed")), ui::tr(N_("Keep mine")))) { // la molette sur « Garder »
                try_gcode("M2002 R");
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

// ---- Atelier › Réglages du MMU ----

MI_MMU_SPEED::MI_MMU_SPEED()
    : IWindowMenuItem(_("Pulley speed"), &img::speed_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {
    const ms::Saved s = ms::saved();
    put(text, s.speed ? N_("Pulley speed\n%d mm/s, measured") : N_("Pulley speed\n%d mm/s (Prusa), not measured"), int(ms::speed_of(s)));
    SetLabel(string_view_utf8::MakeRAM(text.data()));
}

void MI_MMU_SPEED::click(IWindowMenu &) {
    open_screen<ScreenMmuSpeed>();
}

// ---- Atelier › Infos du MMU ----

MI_TIP_SLOT::MI_TIP_SLOT(uint8_t slot)
    : IWindowMenuItem({}, &img::info_16x16, is_enabled_t::yes, is_hidden_t::no) {
    const tip::Stats s = tip::stats(slot);
    put(text, N_("Filament tip, slot %d"), slot + 1);
    const size_t n = strlen(text.data());
    if (n + 1 >= text.size()) {
        return;
    }
    text[n] = '\n';
    const std::span<char> rest(text.data() + n + 1, text.size() - n - 1);
    if (!s.count) {
        _("No tool change in a print yet").copyToRAM(rest.data(), rest.size());
    } else if (tip::drifting(s)) {
        put(rest, N_("Unusual: %.1f mm (often %.1f \xC2\xB1 %.1f)"), double(tip::mm_of(s.recent)), double(tip::mm_of(s.mean)), double(tip::sigma(s)));
        SetIconId(&img::warning_16x16);
    } else if (s.count == UINT8_MAX) {
        put(rest, N_("Measured %.1f \xC2\xB1 %.1f mm, 255+ changes"), double(tip::mm_of(s.mean)), double(tip::sigma(s))); // MMU-18 : compteur plafonné
    } else {
        put(rest, N_("Measured %.1f \xC2\xB1 %.1f mm, %u changes"), double(tip::mm_of(s.mean)), double(tip::sigma(s)), unsigned(s.count));
    }
    SetLabel(string_view_utf8::MakeRAM(text.data()));
}

} // namespace od3d
