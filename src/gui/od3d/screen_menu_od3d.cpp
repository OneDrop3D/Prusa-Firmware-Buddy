/// @file
#include "screen_menu_od3d.hpp"
#include "menu_od3d.hpp"

#include "value_editor_od3d.hpp"
#include "widgets_od3d.hpp"

#include <algorithm>
#include <cmath>
#include <common/marlin_vars.hpp>
#include <config_store/store_instance.hpp>
#include <cstdio>
#include <feature/od3d/lookahead_od3d.hpp>
#include <feature/od3d/mesh_memory_od3d.hpp>
#include <feature/od3d/pairing_od3d.hpp>
#if !HAS_INDX()
    #include <feature/nozzle_thermal_compensation/nozzle_thermal_compensation.hpp>
#endif
#if HAS_LOADCELL() && HAS_MMU2()
    #include <feature/od3d/pa_od3d.hpp>
    #include <feature/od3d/spool_calib_od3d.hpp>
#endif
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <ScreenHandler.hpp>
#include <window_msgbox.hpp>
#include <feature/od3d/store_od3d.hpp>
#if HAS_MMU2()
    #include <feature/od3d/spool_assign_od3d.hpp>
#endif

namespace od3d {

#if !HAS_INDX()
namespace nozzle_comp = buddy::nozzle_thermal_compensation;
#endif

// ---- Calibrage de l'imprimante (« Fonctions OneDrop3D » avant le 25/11) ----

MI_ADVANCED_CALIB::MI_ADVANCED_CALIB()
    : IWindowMenuItem(_("Advanced calibrations\nOther tests, one by one"), &img::wizard_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_ADVANCED_CALIB::click(IWindowMenu &) {
    open_screen<ScreenMenuAdvancedCalib>();
}

ScreenMenuAdvancedCalib::ScreenMenuAdvancedCalib()
    : BasicScreenMenu(_("Advanced calib.")) {
    // Les menus de Prusa par ce qu'ils règlent, avec les mots des calibrations essentielles
    Item<MI_INPUT_SHAPER>().SetLabel(_("Ringing on prints\nInput shaper filters, on or off"));
#if HAS_PHASE_STEPPING()
    Item<MI_PHASE_STEPPING_SCREEN>().SetLabel(_("Motor vibrations\nPhase stepping: back to Prusa"));
    lock_while_printing(Item<MI_PHASE_STEPPING_SCREEN>());
#endif
}

#if HAS_PHASE_STEPPING()
void ScreenMenuAdvancedCalib::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP) {
        lock_while_printing(Item<MI_PHASE_STEPPING_SCREEN>());
    }
    BasicScreenMenu::windowEvent(sender, event, param);
}
#endif

#if !HAS_INDX()
MI_NOZZLE_TEMPERATURE::MI_NOZZLE_TEMPERATURE()
    : IWindowMenuItem(_("Nozzle temperature\nExpansion, PID or MPC control"), &img::temperature_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_NOZZLE_TEMPERATURE::click(IWindowMenu &) {
    open_screen<ScreenNozzleTemperature>();
}
#endif

#if HAS_MMU2()
MI_SPOOL_JOIN_SLOTS::MI_SPOOL_JOIN_SLOTS()
    : IWindowMenuItem(_("Spool join\nEmpty spool: another one takes over"), &img::cycle_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_SPOOL_JOIN_SLOTS::click(IWindowMenu &) {
    open_screen<ScreenSpoolJoin>();
}
#endif

MI_PAIR_PRINTFORGE::MI_PAIR_PRINTFORGE()
    : IWindowMenuItem(_("Pair PrintForge\n6-digit code to pair PrintForge"), &img::transfer_icon_16x16, is_enabled_t::yes, is_hidden_t::no) {}

void MI_PAIR_PRINTFORGE::click(IWindowMenu &) {
    // PrintForge reçoit le mot de passe PrusaLink : sans lui, il n'y a rien à transmettre.
    if (!config_store().prusalink_enabled.get()) {
        MsgBoxWarning(_("Turn on PrusaLink first: Settings > Network > PrusaLink."), Responses_Ok);
        return;
    }
    if (!config_store().prusalink_password.get()[0]) {
        MsgBoxWarning(_("The PrusaLink password is empty: Settings > Network > PrusaLink."), Responses_Ok);
        return;
    }
    char code[8];
    snprintf(code, sizeof(code), "%06lu", static_cast<unsigned long>(od3d::pairing::start()));
    StringViewUtf8Parameters<8> params;
    // STYLO-10 : se referme quand le code ne vaut plus (servi, 5 mauvais codes, 5 minutes passées) : il ne reste pas affiché
    MsgBoxBuilder {
        .type = MsgBoxType::info,
        .text = _("Type this code in PrintForge:\n\n%s\n\nValid for 5 minutes.").formatted(params, code),
        .responses = Responses_Ok,
        .loop_callback = [] {
            if (!od3d::pairing::active()) {
                Screens::Access()->close_dialog();
            }
        },
    }
        .exec();
    const bool served = od3d::pairing::served();
    const bool expired = !od3d::pairing::active(); // STY-2 : la fenêtre s'est fermée seule, sans réussite
    od3d::pairing::stop();
    if (served) {
        MsgBoxInfo(_("PrintForge is paired."), Responses_Ok);
    } else if (expired) {
        MsgBoxWarning(_("Code expired. Start again."), Responses_Ok);
    }
}

MI_UI_MEASURE::MI_UI_MEASURE()
    : IWindowMenuItem(_("Screen timing to USB\nDrawing times in OD3D_UI.CSV"), &img::speed_16x16, is_enabled_t::yes, is_hidden_t::no) {
    lock_while_printing(*this);
}

void MI_UI_MEASURE::Loop() {
    lock_while_printing(*this);
}

void MI_UI_MEASURE::click(IWindowMenu &) {
    if (marlin_client::is_printing()) {
        MsgBoxWarning(_("Not while printing."), Responses_Ok);
        return;
    }
    if (!marlin_vars().media_inserted.get()) {
        MsgBoxWarning(_("Insert a USB drive"), Responses_Ok);
        return;
    }
    if (try_gcode("M2010")) {
        MsgBoxInfo(_("Screen timings added to OD3D_UI.CSV on the USB drive."), Responses_Ok);
    }
}

// Titre court : l'en-tête n'a la place que de 19 caractères (petite police, heure sur 24 h)
ScreenMenuFeatures::ScreenMenuFeatures()
    : BasicScreenMenu(_("Tuning")) {} // « Calibrage » : le titre du bloc de l'onglet Réglages

// ---- Ventilation anticipée (F26) ----

namespace {

    constexpr NumericInputConfig fan_lead_config {
        .min_value = 0,
        .max_value = 1,
        .step = 0.1f,
        .special_value = 0, ///< « Désactivé » : comme Prusa
        .special_value_str = N_("Disabled"), // le mot des lignes voisines (audit du 22/12, n° 135)
        .max_decimal_places = 1,
        .unit = Unit::second,
    };

} // namespace

// Vaut tout de suite, impression comprise (seules les hausses du ventilateur sont avancées)
MI_FAN_LEAD::MI_FAN_LEAD()
    // Sans icône au constructeur : WI_LAMBDA_LABEL_t réserverait alors à la valeur la place d'une icône
    : WI_LAMBDA_LABEL_t(_("Fan lead\nPrint fan speeds up to 1 s early"), nullptr, is_enabled_t::yes, is_hidden_t::no, [](const std::span<char> &buffer) {
        const unsigned ds = lookahead::fan_lead_ds();
        if (ds == 0) {
            _("Disabled").copyToRAM(buffer.data(), buffer.size());
        } else {
            snprintf(buffer.data(), buffer.size(), "%u.%u s", ds / 10, ds % 10);
        }
    }) {
    SetIconId(&img::fan_16x16);
    fit();
}

void MI_FAN_LEAD::fit() {
    std::array<char, GuiDefaults::infoDefaultLen> text;
    printAs(text);
    extension_width = value_width(text.data()); // audit du 22/12, n° 52
    Invalidate(); // toute la ligne : la 2e ligne suit la place de la valeur
}

void MI_FAN_LEAD::click(IWindowMenu &menu) {
    if (const auto v = ValueEditor::exec(_("Fan lead"), lookahead::fan_lead_ds() / 10.0f, fan_lead_config, nullptr, nullptr, ValueEditor::row(menu, *this))) {
        lookahead::set_fan_lead_ds(static_cast<uint8_t>(std::lround(*v * 10)));
        fit();
    }
}

#if HAS_LOADCELL() && HAS_MMU2()
// ---- PA de l'imprimante (F4) ----

// Vaut dès le prochain changement d'outil ou M572 ; la mesure se lance depuis la fiche de la bobine (puce « PA »).
MI_PA_PRINTER_WINS::MI_PA_PRINTER_WINS()
    : WI_ICON_SWITCH_OFF_ON_t(pa::printer_wins(), _("Printer PA wins\nMeasured PA replaces the slicer's M572"), &img::nozzle_16x16) {}

void MI_PA_PRINTER_WINS::OnChange(size_t) {
    pa::set_printer_wins(value()); // coupe aussi « PA automatique »
}

void MI_PA_PRINTER_WINS::Loop() {
    set_value(pa::printer_wins());
}

// Vaut dès la prochaine impression (mesure mise en file au départ, avant le G-code de départ du trancheur)
MI_PA_AUTO::MI_PA_AUTO()
    : MenuItemSelectMenu(_("Automatic PA\nShort test before printing")) {
    SetIconId(&img::nozzle_16x16);
    set_current_item(int(pa::auto_mode()));
}

void MI_PA_AUTO::Loop() {
    set_current_item(int(pa::auto_mode())); // suit le réglage coupé par « le PA de l'imprimante prime » (REG-1)
}

int MI_PA_AUTO::item_count() const {
    return pa::auto_mode_count;
}

string_view_utf8 MI_PA_AUTO::build_item_text(int index, StringViewUtf8ParamBase &) const {
    switch (pa::AutoMode(index)) {
    case pa::AutoMode::off:
        return _("Disabled");
    case pa::AutoMode::first_print:
        return _("New spool"); // règle du 25/11 : une seule couleur à calibrer, celle de la première couche
    }
    return string_view_utf8::MakeNULLSTR();
}

bool MI_PA_AUTO::on_item_selected(const OnItemSelectedArgs &args) {
    pa::set_auto_mode(pa::AutoMode(args.new_index));
    return true;
}

// Vaut dès la prochaine mesure en un clic (fiche de la bobine › PA, où le même réglage se change aussi)
MI_PA_LARGE::MI_PA_LARGE()
    : WI_ICON_SWITCH_OFF_ON_t(pa::large_pattern(), _("Large PA pattern\nManual: numbered lines, pick by eye"), &img::nozzle_16x16) {}

void MI_PA_LARGE::OnChange(size_t) {
    pa::set_large_pattern(value());
}

#endif

#if OD3D_MESH_MEMORY()
// ---- Maillage du plateau gardé (F44) ----

// Vaut dès la prochaine impression (G29 P1 du G-code de départ) ; « Avant l'impression » peut le changer pour une
// impression (« Maillage : repris / nouveau »)
MI_MESH_REUSE::MI_MESH_REUSE()
    : MenuItemSelectMenu(_("Reuse bed mesh\nCan be changed before each print")) {
    SetIconId(&img::heatbed_16x16);
    const auto &choices = mesh_memory::age_choices;
    const auto it = std::find(choices.begin(), choices.end(), mesh_memory::max_age_hours());
    set_current_item(it == choices.end() ? 0 : int(it - choices.begin()));
}

int MI_MESH_REUSE::item_count() const {
    return int(mesh_memory::age_choices.size());
}

string_view_utf8 MI_MESH_REUSE::build_item_text(int index, StringViewUtf8ParamBase &params) const {
    const uint8_t hours = mesh_memory::age_choices[size_t(index)];
    return hours == 0 ? _("Disabled") : _("%d h max").formatted(params, int(hours));
}

bool MI_MESH_REUSE::on_item_selected(const OnItemSelectedArgs &args) {
    mesh_memory::set_max_age_hours(mesh_memory::age_choices[size_t(args.new_index)]);
    return true;
}

MI_MESH_REDO::MI_MESH_REDO()
    : IWindowMenuItem(_("Redo bed mesh\nFull probing at the next print"), &img::heatbed_16x16, is_enabled_t::yes, is_hidden_t::no) {}

void MI_MESH_REDO::click(IWindowMenu &) {
    mesh_memory::forget();
    MsgBoxInfo(_("The saved bed mesh is cleared: the next print probes the whole print area."), Responses_Ok);
}

#endif

#if !HAS_INDX()
// ---- Température de la buse (F2) ----

// Pas pendant une impression : le Z changerait d'un coup (jusqu'à 0,05 mm à 280 °C).
MI_NOZZLE_THERMAL_COMPENSATION::MI_NOZZLE_THERMAL_COMPENSATION()
    : WI_ICON_SWITCH_OFF_ON_t(nozzle_comp::is_enabled(), _("Nozzle expansion\nFixes Z as the hot nozzle grows longer"), &img::nozzle_16x16,
        marlin_client::is_printing() ? is_enabled_t::no : is_enabled_t::yes) {}

void MI_NOZZLE_THERMAL_COMPENSATION::OnChange(size_t) {
    nozzle_comp::set_enabled(value());
}

void MI_NOZZLE_THERMAL_COMPENSATION::Loop() {
    lock_while_printing(*this); // construit pendant une impression, il restait grisé ensuite ; REGL-15 : son toucher le dit
}

// Même calcul que le firmware, d'après la cible de la buse (lue côté interface, pas le terme du serveur Marlin)
MI_NOZZLE_THERMAL_CORRECTION::MI_NOZZLE_THERMAL_CORRECTION()
    : MenuItemAutoUpdatingLabel(_("Current correction"), "%+.3f mm", [](auto *) -> float {
        return nozzle_comp::is_enabled() ? nozzle_comp::elongation_vs_reference_mm(marlin_vars().active_hotend().target_nozzle.get(), nozzle_comp::slope_mm_per_c()) : 0.0f;
    }) {
    SetIconId(&img::z_axis_16x16);
}

ScreenNozzleTemperature::ScreenNozzleTemperature()
    : BasicScreenMenu(_("Nozzle temp.")) {}

#endif

#if HAS_MMU2()
// ---- Relais de bobine (F3) ----

// Les relais sont lus au départ de chaque impression : un changement vaut pour la suivante.
MI_SPOOL_JOIN::MI_SPOOL_JOIN()
    : WI_ICON_SWITCH_OFF_ON_t(od3d_store().od3d_spool_join.get(), _("Automatic join\nSame material and same color"), &img::cycle_16x16) {}

void MI_SPOOL_JOIN::OnChange(size_t) {
    od3d_store().od3d_spool_join.set(value());
}

void MI_SPOOL_JOIN::Loop() {
    set_value(od3d_store().od3d_spool_join.get()); // rallumé par une règle choisie dessous
}

MI_SPOOL_JOIN_TARGET::MI_SPOOL_JOIN_TARGET(uint8_t slot)
    : MenuItemSelectMenu({})
    , slot(slot) {
    SetLabel(_("When %i runs out").formatted(label_params, slot + 1));
    SetIconId(&img::cycle_16x16);
    set_behavior(Behavior::quick_cycle);
    set_is_hidden(!VirtualToolIndex::from_raw(slot).is_enabled());
    const uint8_t target = od3d_store().od3d_spool_join_target.get(slot);
    set_current_item(target < VirtualToolIndex::count ? target + 1 : 0);
}

int MI_SPOOL_JOIN_TARGET::item_count() const {
    return VirtualToolIndex::count + 1;
}

string_view_utf8 MI_SPOOL_JOIN_TARGET::build_item_text(int index, StringViewUtf8ParamBase &params) const {
    // REGL-3 : sans règle, les relais automatiques valent encore (même matière et couleur) : pas « ne rien faire »
    return index == 0 ? _("Auto") : _("Slot %i").formatted(params, index);
}

bool MI_SPOOL_JOIN_TARGET::on_item_selected(const OnItemSelectedArgs &args) {
    int index = args.new_index;
    if (index == slot + 1) {
        index = (index + 1) % item_count(); // un emplacement ne prend pas le relais de lui-même : valeur suivante
    }
    od3d_store().od3d_spool_join_target.set(slot, index == 0 ? uint8_t(0xff) : uint8_t(index - 1));
    if (index != 0) {
        od3d_store().od3d_spool_join.set(true); // relais éteint, la règle ne servirait à rien
        // REGL-4 : une autre matière, la règle sera ignorée au départ (MAT-1) ; gardée (la bobine peut changer d'ici là),
        // mais dite, comme « Bobines » pendant l'impression
        const auto a = spool_assign::read_spool(slot);
        const auto b = spool_assign::read_spool(uint8_t(index - 1));
        if (a.material[0] && b.material[0] && !spool_assign::same_material(a, b)) { // RG1-1 : pas de matière connue, pas d'« autre »
            show_notice(_("Other material:\nnot possible"), true);
        }
    }
    set_current_item(index);
    return false; // valeur déjà posée
}

ScreenSpoolJoin::ScreenSpoolJoin()
    : BasicScreenMenu(_("Spool Join")) {}
#endif

} // namespace od3d
