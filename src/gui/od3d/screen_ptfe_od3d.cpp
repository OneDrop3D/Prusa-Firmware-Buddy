/// @file
#include "screen_ptfe_od3d.hpp"
#include "accelerometer_guide_od3d.hpp" // accelerometer_off_nozzle
#include "confirm_od3d.hpp"

#include "screen_calib_assistant_od3d.hpp"
#include "screen_mmu_od3d.hpp"

#include <common/marlin_vars.hpp>
#include <cstdio>
#include <cstring>
#include <feature/od3d/calib_assistant_od3d.hpp>
#include <feature/od3d/nozzle_expansion_od3d.hpp>
#include <feature/od3d/ptfe_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <window_msgbox.hpp>

namespace od3d {

namespace {

    namespace pt = ptfe;

    uint8_t chosen_slot = 0; ///< dernier choix, mis en avant au retour ; gardé tant que l'imprimante reste allumée

    /// Rien d'autre en cours (sinon, le dit). Le déchargement chauffe : jamais pendant une série, ni avant « Retirez
    /// l'accéléromètre »
    bool printer_free() {
        if (marlin_client::is_printing()) {
            MsgBoxWarning(_("Not while printing."), Responses_Ok);
            return false;
        }
        if (calibration_assistant_active() || marlin_vars().is_processing.get()) {
            MsgBoxWarning(_("Printer is busy. Please try repeating the action later."), Responses_Ok);
            return false;
        }
        return accelerometer_off_nozzle();
    }

    /// Choix d'une bobine : confirmation, puis la mesure ; refusée, le choix reste ouvert pour une autre bobine
    bool start_with(uint8_t slot) {
        chosen_slot = slot;
        StringViewUtf8Parameters<4> params;
        // Retour du 22/11 : « ça ralentit toujours au même endroit » pendant la mesure, c'est voulu : on le dit avant
        const string_view_utf8 question = _("Start the measurement?\nPreload the spool of slot %d first. The MMU sends it to the extruder and back twice. It slows down after 341 mm: that is normal.").formatted(params, slot + 1);
        if (!confirm(question, style::Tone::neutral, ui::tr(N_("Start")), ui::tr(N_("Not now")))) {
            return false;
        }
        // La seule chauffe : sortir une bobine restée dans la buse (retour du 20/12) ; M702 la coupe à la fin. Pas sortie :
        // M1999 refuse et dit pourquoi
        const bool unload = nozzle_expansion::filament_loaded();
        if (unload && !confirm(_("Filament is still in the nozzle. The nozzle heats only to unload it, then the measurement runs without heating. Continue?"), style::Tone::neutral, ui::tr(N_("Unload, then measure")), ui::tr(N_("Not now")))) {
            return false;
        }
        // De nouveau après les questions : une impression a pu partir du réseau pendant qu'elles attendaient
        if (!printer_free() || (unload && !try_gcode("M702 W2"))) {
            return false;
        }
        char gcode[16];
        snprintf(gcode, sizeof(gcode), "M1999 B1 P%u", unsigned(slot));
        return try_gcode(gcode); // UI-35 : file pleine, le choix reste ouvert
    }

} // namespace

const char *ptfe_result_text(ptfe::Result result) {
    switch (result) {
    case pt::Result::none:
        return N_("Not measured yet");
    case pt::Result::running:
        return N_("Measuring...");
    case pt::Result::saved:
        return nullptr; // chiffres : show()
    case pt::Result::refused_printing:
        return N_("Not while printing");
    case pt::Result::refused_mmu:
        return N_("MMU not ready: wait, then try again");
    case pt::Result::refused_sensor:
        return N_("Toolhead sensor off: turn it on first");
    case pt::Result::refused_extruder:
        return N_("Filament in the extruder: unload it first");
    case pt::Result::refused_selector:
        return N_("Filament in the selector: unload it first");
    case pt::Result::no_trigger:
        return N_("Nothing seen within 1000 mm: check the tube");
    case pt::Result::too_short:
        return N_("Tube under 341 mm: unchanged");
    case pt::Result::too_long:
        return N_("Tube over 1000 mm (MMU max): unchanged");
    case pt::Result::interrupted:
        return N_("Load interrupted: check the MMU, try again");
    case pt::Result::not_applied:
        return N_("Measured, but the MMU refused it: try again");
    }
    return nullptr;
}

MI_PTFE_AUTO::MI_PTFE_AUTO()
    : IWindowMenuItem(_("Measure automatically\nWith a preloaded spool"), &img::spool_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_PTFE_AUTO::click(IWindowMenu &) {
    open_screen<ScreenPtfe>();
}

MI_PTFE_LENGTH_NOW::MI_PTFE_LENGTH_NOW()
    : MenuItemAutoUpdatingLabel(_("Front PTFE Length"), "%d mm", [](auto *) -> int {
        return marlin_vars().mmu2_bowden_length.get();
    }) {
    SetIconId(&img::metrics_16x16);
}

MI_PTFE_START::MI_PTFE_START()
    : IWindowMenuItem(_("Measure the tube\nThe MMU loads the spool twice"), &img::wizard_16x16, is_enabled_t::yes, is_hidden_t::no) {}

void MI_PTFE_START::click(IWindowMenu &) {
    if (!printer_free()) {
        return;
    }
    // Titre court : l'en-tête n'en montre que 16 caractères (heure sur 12 h), 19 sur 24 h
    open_slot_pick(_("Which spool?"), _("Spool preloaded in the MMU"), chosen_slot, start_with);
}

MI_PTFE_RESULT::MI_PTFE_RESULT()
    : IWindowMenuItem(_("Last measurement"), &img::info_16x16, is_enabled_t::yes, is_hidden_t::no) {
    show();
}

void MI_PTFE_RESULT::Loop() {
    show();
}

void MI_PTFE_RESULT::show() {
    pt::Status s = pt::status();
    if (s.result == pt::Result::none) {
        if (const auto kept = calib_assistant::stored_values(size_t(calib_registry::Test::mmu_ptfe)).v; kept[0] > 0) {
            s = { pt::Result::saved, uint16_t(kept[1]), uint16_t(kept[0]), 0 };
        }
    }
    const bool not_applied = s.result == pt::Result::not_applied;
    const uint32_t key = (uint32_t(s.result) << 24) | (uint32_t(not_applied ? s.mmu_mm : s.measured_mm) << 12) | s.saved_mm; // mm ≤ 4095 : 12 bits chacun
    if (key == shown_key) {
        return;
    }
    shown_key = key;
    _("Last measurement").copyToRAM(text.data(), text.size());
    size_t n = strlen(text.data());
    if (n + 1 >= text.size()) {
        return;
    }
    text[n++] = '\n';
    char format[64];
    if (not_applied) {
        // Les deux valeurs : la longueur écrite et celle que le MMU a gardée (relue)
        _("Not applied: MMU %u mm, asked %u").copyToRAM(format, sizeof(format));
        snprintf(text.data() + n, text.size() - n, format, unsigned(s.mmu_mm), unsigned(s.saved_mm));
    } else if (const char *line = ptfe_result_text(s.result)) {
        _(line).copyToRAM(text.data() + n, text.size() - n);
    } else {
        // Une seule longueur réglée ; la distance mesurée entre parenthèses (« 2 données » : laquelle compte ?)
        _("Saved %u mm (sensor at %u mm)").copyToRAM(format, sizeof(format));
        snprintf(text.data() + n, text.size() - n, format, unsigned(s.saved_mm), unsigned(s.measured_mm));
    }
    const bool failed = s.result != pt::Result::none && s.result != pt::Result::running && s.result != pt::Result::saved;
    SetIconId(failed ? &img::warning_16x16 : &img::info_16x16);
    SetLabel(string_view_utf8::MakeRAM(text.data()));
}

ScreenPtfe::ScreenPtfe()
    : BasicScreenMenu(_("MMU tube")) {
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant la mesure (audit du 22/12, n° 28)
}

} // namespace od3d
