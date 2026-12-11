/// @file
#include "screen_temperatures_od3d.hpp"

#include "menu_od3d.hpp"
#include "thumbnail_od3d.hpp"
#include "value_editor_od3d.hpp"

#include <algorithm>
#include <cmath>
#include <common/conversions.hpp>
#include <common/marlin_vars.hpp>
#include <config_store/store_instance.hpp>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <feature/chamber/chamber.hpp>
#include <feature/od3d/chamber_climate_od3d.hpp>
#include <feature/xbuddy_extension/xbuddy_extension.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <numeric_input_config_common.hpp>
#include <option/has_chamber_api.h>
#include <option/has_chamber_filtration_api.h>
#include <option/xbuddy_extension_variant.h>
#include <option/has_toolchanger.h>
#if HAS_TOOLCHANGER()
    #include <screen_menu_temperature_and_fans.hpp>
#endif
#include <screen/filament/screen_filament_management_list.hpp>
#include <timing.h>
#include <tool_index.hpp>

static_assert(HAS_CHAMBER_API() && HAS_CHAMBER_FILTRATION_API() && XBUDDY_EXTENSION_VARIANT_IS_STANDARD(), "Températures OneDrop3D : CORE One");

namespace od3d {

namespace {

    constexpr uint32_t sample_ms = 2000;

    /// « 230° », « --° » sans mesure
    void degrees(char (&out)[8], int16_t value) {
        if (value < 0) {
            strlcpy(out, "--\xC2\xB0", sizeof(out));
        } else {
            snprintf(out, sizeof(out), "%d\xC2\xB0", std::min<int>(value, 999));
        }
    }

    // ---- Éditeurs des cibles (limites de Prusa : numeric_input_config_common) ----

    void edit_nozzle() {
        const auto tool = PhysicalToolIndex::currently_selected_opt();
        if (!tool) {
#if HAS_TOOLCHANGER()
            open_screen<ScreenMenuTemperatureAndFans>(); // IF-03 : INDX sans tête prise, le menu de Prusa règle chaque tête
#endif
            return; // pas d'outil actif : comme le menu Prusa, rien à régler ici
        }
        NumericInputConfig config = numeric_input_config::nozzle_temperature(*tool);
        config.step = 5;
        if (const auto v = ValueEditor::exec(_("Nozzle"), marlin_vars().hotend(*tool).target_nozzle.get(), config)) {
            marlin_client::set_target_nozzle(static_cast<int16_t>(*v), *tool);
        }
    }

    void edit_bed() {
        NumericInputConfig config = numeric_input_config::bed_temperature;
        config.step = 5;
        if (const auto v = ValueEditor::exec(_("Bed"), marlin_vars().target_bed.get(), config)) {
            marlin_client::set_target_bed(static_cast<int16_t>(*v));
        }
    }

    void edit_chamber() {
        auto &chamber = buddy::chamber();
        if (!chamber.capabilities().temperature_control_at_this_moment()) {
            return; // ventilateurs de la chambre en manuel : la cible n'agit pas (le menu Prusa grise aussi la ligne)
        }
        const NumericInputConfig &config = numeric_input_config::chamber_temp_with_off();
        const float current = static_cast<float>(chamber.effective_target_temperature().value_or(0));
        if (const auto v = ValueEditor::exec(_("Chamber"), current, config)) {
            od3d::chamber_climate::request_target(*v); // tout de suite, même pendant une attente (un M141 en file attendait)
        }
    }

    void edit_print_fan() {
        static constexpr NumericInputConfig config = {
            .max_value = 100,
            .step = 5,
            .special_value = 0,
            .unit = Unit::percent,
        };
        if (const auto v = ValueEditor::exec(_("Part fan"), val_mapping(false, marlin_vars().print_fan_speed, 255, 100), config)) {
            marlin_client::set_fan_speed(val_mapping(true, static_cast<uint8_t>(*v), 100, 255)); // comme MI_PRINTFAN
        }
    }

    void edit_chamber_fans() {
        // Comme MI_XBUDDY_EXTENSION_COOLING_FANS : la valeur spéciale est le mode automatique
        auto &exb = buddy::xbuddy_extension();
        if (exb.status() == buddy::XBuddyExtension::Status::disabled) {
            return;
        }
        using XBE = buddy::XBuddyExtension;
        NumericInputConfig config = exb.using_filtration_fan_instead_of_cooling_fans() ? numeric_input_config::percent_with_disabled : numeric_input_config::percent_with_auto;
        config.step = 5;
        const float current = exb.fan_target_pwm(XBE::Fan::cooling_fan_1).transform(XBE::FanPWM::to_percent_static).value_or(static_cast<int8_t>(*config.special_value));
        if (const auto v = ValueEditor::exec(_("Chamber fans"), current, config)) {
            XBE::FanPWMOrAuto target = pwm_auto;
            if (*v != *config.special_value) {
                target = XBE::FanPWM::from_percent(static_cast<int8_t>(*v));
            }
            exb.set_fan_target_pwm(XBE::Fan::cooling_fan_1, target);
        }
    }

    /// Les cartes de la chambre sont grisées quand elles ne peuvent rien régler (leur toucher ne faisait rien)
    bool chamber_settable() {
        return buddy::chamber().capabilities().temperature_control_at_this_moment();
    }
    bool chamber_fans_settable() {
        return buddy::xbuddy_extension().status() != buddy::XBuddyExtension::Status::disabled;
    }

    void toggle_filtration() {
        // « Filtration pendant l'impression » de Réglages › Filtration de la chambre
        config_store().chamber_print_filtration_enable.set(!config_store().chamber_print_filtration_enable.get());
    }

    void preheat() {
        marlin_client::gcode("M1700 T-1"); // le préchauffage de Prusa (liste des filaments), comme son accueil
    }

    void open_presets() {
        open_screen<ScreenFilamentManagementList>(); // filaments de Prusa : buse, plateau, chambre, filtration...
    }

    void cooldown() {
        // Comme MI_TEMPERATURE_AND_FANS_COOLDOWN de Prusa
        for (const auto tool : PhysicalToolIndex::all()) {
            marlin_client::set_target_nozzle(0, tool);
        }
        marlin_client::set_target_bed(0);
        marlin_client::set_fan_speed(0);
    }

    using Action = void (*)();
    /// L'action de chaque élément, dans l'ordre des Tag
    constexpr Action actions[] = { edit_nozzle, edit_bed, edit_chamber, edit_print_fan, edit_chamber_fans, toggle_filtration, preheat, open_presets, cooldown };
    static_assert(std::size(actions) == TemperaturesModel::tag_count);

    /// Ventilateur et ventilateurs de la chambre en %, -1 : auto ; filtration : 0 ou 1
    int16_t read_fan(uint8_t fan) {
        switch (fan) {
        case 0:
            return val_mapping(false, marlin_vars().print_fan_speed, 255, 100);
        case 1: {
            auto &exb = buddy::xbuddy_extension();
            return exb.fan_target_pwm(buddy::XBuddyExtension::Fan::cooling_fan_1).transform(buddy::XBuddyExtension::FanPWM::to_percent_static).value_or(int8_t(-1));
        }
        default:
            return config_store().chamber_print_filtration_enable.get();
        }
    }

} // namespace

// ---- Boutons ----

// style-debut: TextButton garde son dessin pour l'écran des objets à annuler (screen_objects_od3d.hpp) ; B7 le retire

TextButton::TextButton(window_t *parent, Rect16 body, Action action, const string_view_utf8 &label, const img::Resource *icon, Color body_color, Color fg)
    : Card(parent, style::with_ring(body), action, body_color, style::screen, style::radius_big)
    , label(label)
    , icon(icon)
    , fg(fg) {}

void TextButton::enable(bool set) {
    if (set == IsEnabled()) {
        return;
    }
    set_enabled(set);
    if (fg == style::on_accent) {
        body_color = set ? style::accent : style::secondary;
    }
    Invalidate();
}

void TextButton::draw_content(Rect16 body) {
    const Color color = IsEnabled() ? fg : style::text_faint;
    const uint16_t text_w = std::min<int>(label.computeNumUtf8Chars() * width(Font::small), body.Width() - 16); // style: dessin de TextButton (écran des objets)
    const uint16_t icon_w = icon ? icon->w + 8 : 0;
    const int16_t x = body.Left() + (body.Width() - icon_w - text_w) / 2;
    const int16_t y = body.Top() + (body.Height() - height(Font::small)) / 2; // style: dessin de TextButton (écran des objets)
    if (icon) {
        // Sur l'orange, l'icône blanche est inversée (noire)
        const ropfn rop = !IsEnabled() ? ropfn { .shadow = is_shadowed::yes } : fg == style::on_accent ? ropfn { .swap_bw = has_swapped_bw::yes } : ropfn {};
        draw_icon({ x, y }, *icon, fill(), rop);
    }
    draw_text(Rect16(x + icon_w, y, text_w, height(Font::small)), label, Font::small, color, fill()); // style: dessin de TextButton (écran des objets)
}
// style-fin

// ---- Écran ----

ScreenTemperatures::ScreenTemperatures()
    : ScreenTemperatures(std::make_index_sequence<TemperaturesModel::tag_count>()) {}

template <size_t... I>
ScreenTemperatures::ScreenTemperatures(std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<TemperaturesModel, draw_temperatures>, &model, &model.chrome, style::page_area)
    , header(this, _("Temperatures"), true)
    , zones { ui::Zone(this, temps::body(I), I)... }
    , tabs(this, section_tab())
    , last_sample_ms(ticks_ms()) {
    update(true);
    zones[TemperaturesModel::tag_nozzle].SetFocus();
}

void ScreenTemperatures::enable(uint8_t tag, bool on) {
    using M = TemperaturesModel;
    if (tag < M::tag_fan) {
        model.heaters[tag].enabled = on;
    } else if (tag < M::tag_preheat) {
        model.fans[tag - M::tag_fan].enabled = on;
    }
    zones[tag].enable(on); // repeinte si elle change ; inactive, elle passe le focus
}

void ScreenTemperatures::update(bool first) {
    using M = TemperaturesModel;
    const bool sample = ticks_diff(ticks_ms(), last_sample_ms) >= int32_t(sample_ms);
    if (sample) {
        last_sample_ms = ticks_ms();
    }
    for (uint8_t i = 0; i < model.heaters.size(); ++i) {
        M::Heater &h = model.heaters[i];
        Reading r;
        switch (i) {
        case M::tag_nozzle:
            r.current = Temps::read().nozzle; // l'arrondi à hystérésis de l'en-tête : les mêmes chiffres, sans sautiller
            r.target = nozzle_shown().target; // INDX sans tête prise : la tête montrée par Temps::read()
            break;
        case M::tag_bed:
            r.current = Temps::read().bed;
            r.target = static_cast<int16_t>(marlin_vars().target_bed.get());
            r.slow = chamber_climate::status().active;
            break;
        default:
            r.current = Temps::read().chamber;
            r.target = static_cast<int16_t>(std::lround(static_cast<float>(buddy::chamber().effective_target_temperature().value_or(0))));
            break;
        }
        if (first) {
            h.history.fill(r.current);
        } else if (sample) {
            std::rotate(h.history.begin(), h.history.begin() + 1, h.history.end());
            h.history.back() = r.current;
            mark(temps::graph(i));
        }
        if (i == M::tag_chamber) {
            enable(i, chamber_settable()); // grisée quand sa cible n'agit pas (son toucher ne faisait rien)
        }
        if (!first && r == readings[i]) {
            continue;
        }
        readings[i] = r;
        // « 230° », puis « cible 230 °C », puis l'état : stable (écart ≤ 1 °C), chauffe, refroidit
        char value[8];
        degrees(value, r.current);
        strlcpy(h.value.data(), value, h.value.size());
        if (r.target > 0) {
            StringViewUtf8Parameters<8> params;
            _("target %d°C").formatted(params, r.target).copyToRAM(h.target);
        } else {
            _("no target").copyToRAM(h.target);
        }
        h.target_c = r.target;
        h.state = {};
        h.state_tone = style::Tone::accent;
        if (r.current >= 0 && r.target > 0) {
            if (std::abs(r.current - r.target) <= 1) {
                h.state = ui::tr(N_("stable"));
                h.state_tone = style::Tone::neutral;
            } else {
                h.state = r.current < r.target ? ui::tr(N_("heating")) : ui::tr(N_("cooling"));
            }
        } else if (i != M::tag_chamber && r.current > 45) {
            h.state = ui::tr(N_("cooling")); // chauffe arrêtée, encore chaud
        }
        if (r.slow) {
            h.state = ui::tr(N_("slow cool-down")); // F29 : paliers de la descente douce (Refroidir l'arrête)
            h.state_tone = style::Tone::accent;
        }
        mark(style::with_ring(temps::heater(i)));
    }

    for (uint8_t i = 0; i < model.fans.size(); ++i) {
        M::Fan &f = model.fans[i];
        if (i == 1) {
            enable(M::tag_chamber_fans, chamber_fans_settable());
        }
        const int16_t v = read_fan(i);
        if (!first && v == fan_values[i]) {
            continue;
        }
        fan_values[i] = v;
        if (i == 2) {
            f.value = {};
            f.accessory = v ? ui::Accessory::toggle_on : ui::Accessory::toggle_off;
        } else if (i == 1 && v < 0) {
            f.value = ui::tr(N_("Auto"));
        } else {
            snprintf(f.percent.data(), f.percent.size(), "%d %%", v);
            f.value = ui::raw(f.percent.data());
        }
        mark(style::with_ring(temps::fan(i)));
    }

    // Comme Prusa : pas de préchauffage (M1700) ni de « Refroidir » pendant une impression
    const bool idle = !marlin_client::is_printing();
    if (idle != model.idle) {
        model.idle = idle;
    }
    enable(M::tag_preheat, idle);
    enable(M::tag_cooldown, idle);
    if (window_t *focused = get_focused_child_window(); focused && !focused->IsEnabled()) {
        zones[M::tag_nozzle].SetFocus();
    }
}

void ScreenTemperatures::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::HELD_RELEASED && GetFirstDialog()) {
        return; // sous l'éditeur, l'appui long ne referme pas l'écran
    }
    if (event == GUI_event_t::LOOP) {
        update();
    }
    if (event == GUI_event_t::CHILD_CLICK) {
        if (const size_t tag = reinterpret_cast<uintptr_t>(param); tag < std::size(actions)) {
            actions[tag]();
            update();
        }
        return;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

} // namespace od3d
