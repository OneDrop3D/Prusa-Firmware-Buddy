/// @file
#include "screen_settings_od3d.hpp"
#include "confirm_od3d.hpp"

#include "widgets_od3d.hpp"

#include <config_store/store_instance.hpp>
#include <feature/od3d/heat_soak_od3d.hpp>
#include <feature/od3d/speed_limits_od3d.hpp>
#include <feature/od3d/speed_map_od3d.hpp>
#include <feature/od3d/wall_speed_od3d.hpp>
#include <img_resources.hpp>
#include "menu_items_od3d.hpp"
#include "screen_mmu_od3d.hpp"
#include "screen_update_od3d.hpp"
#include "text_od3d.hpp"
#include "theme_od3d.hpp"

#include <bit>
#include <span>
#include <cstdio>
#include <cstring>
#include <feature/od3d/store_od3d.hpp>
#include <feature/od3d/stylo_od3d.hpp>
#include <feature/od3d/update_od3d.hpp>
#include <language_eeprom.hpp>
#include <marlin_client.hpp>
#include <netdev.h>
#include <ScreenHandler.hpp>
#include <screen_menu_experimental_settings.hpp>
#include <screen_menu_info.hpp>
#include <screen_menu_lang_and_time.hpp>
#include <screen_menu_network.hpp>
#include <sound.hpp>
#include <translator.hpp>
#include <option/has_mmu2.h>
#if HAS_MANUAL_BELT_TUNING() && HAS_INPUT_SHAPER_CALIBRATION()
    #include <feature/od3d/calib_assistant_od3d.hpp>
#endif

namespace od3d {

// Vaut dès la prochaine attente (M190, `G29 G`, M109)
MI_HEAT_SOAK_BED::MI_HEAT_SOAK_BED()
    : WI_ICON_SWITCH_OFF_ON_t(!(od3d_store().od3d_heat_soak_off.get() & heat_soak::bed_off), _("Bed heat soak\nOff: faster, uneven 1st layer"), &img::heatbed_16x16) {}

void MI_HEAT_SOAK_BED::OnChange(size_t) {
    heat_soak::set_off(heat_soak::with(heat_soak::off(), heat_soak::bed_off, !value())); // IMP-303
}

MI_HEAT_SOAK_NOZZLE::MI_HEAT_SOAK_NOZZLE()
    : WI_ICON_SWITCH_OFF_ON_t(!(od3d_store().od3d_heat_soak_off.get() & heat_soak::nozzle_off), _("Nozzle settle wait\nOff: no pause at each heat-up"), &img::nozzle_16x16) {}

void MI_HEAT_SOAK_NOZZLE::OnChange(size_t) {
    heat_soak::set_off(heat_soak::with(heat_soak::off(), heat_soak::nozzle_off, !value())); // IMP-303
}

#if HAS_OD3D_STYLO()
MI_PEN_HOLDER::MI_PEN_HOLDER()
    : WI_ICON_SWITCH_OFF_ON_t(od3d_store().od3d_porte_stylo.get(), _("Pen holder mounted\nThe printer allows for its weight"), &img::calibrate_white_16x16) {}

void MI_PEN_HOLDER::OnChange(size_t) {
    stylo::declarer_porte_stylo(value());
}

// Lu au départ de chaque impression (stylo::on_print_start) : changé pendant une impression, il vaut pour la suivante
MI_PEN_HOLDER_3D::MI_PEN_HOLDER_3D()
    : WI_ICON_SWITCH_OFF_ON_t(od3d_store().od3d_porte_stylo_3d.get(), _("3D prints with pen holder\nTurn off if it touches on the right"), &img::print_16x16) {}

void MI_PEN_HOLDER_3D::OnChange(size_t) {
    od3d_store().od3d_porte_stylo_3d.set(value());
}
#endif

#if HAS_OD3D_STYLO()
MI_SPEED_LIMITS::MI_SPEED_LIMITS()
    : MenuItemSelectMenu(_("Speed limits\nTop speed allowed")) {
    SetIconId(&img::speed_16x16);
    set_current_item(int(speed_limits::level()));
}

int MI_SPEED_LIMITS::item_count() const {
    return int(speed_limits::Level::count);
}

string_view_utf8 MI_SPEED_LIMITS::build_item_text(int index, StringViewUtf8ParamBase &) const {
    switch (speed_limits::level_of(uint8_t(index))) {
    case speed_limits::Level::more:
        return _("A bit unlocked");
    case speed_limits::Level::full:
        return _("No one believes");
    default:
        return _("Normal (Prusa)");
    }
}

bool MI_SPEED_LIMITS::on_item_selected(const OnItemSelectedArgs &args) {
    const auto level = speed_limits::level_of(uint8_t(args.new_index));
    if (level == speed_limits::Level::full && !confirm(N_("Unlock the speed?\nUp to 600 mm/s and 25000 mm/s\xC2\xB2: the motors may slip and shift the print. Stay close."), style::Tone::warning, N_("Unlock speed"), N_("Keep the limit"))) {
        return false;
    }
    speed_limits::set_level(level);
    if (level != speed_limits::Level::prusa && config_store().stealth_mode.get()) {
        show_notice(_("Stealth mode keeps\nits own limits")); // le mode furtif passe avant le niveau (audit du 22/12, n° 131)
    }
    return true;
}
#endif

namespace {
    template <class... Items, class Menu>
    void lock_all(Menu &menu) {
        (lock_while_printing(menu.template Item<Items>()), ...);
    }
} // namespace

MI_WALL_SPEED::MI_WALL_SPEED()
    : WI_ICON_SWITCH_OFF_ON_t(wall_speed::enabled, _("Calmer visible walls\nSkip the critical speeds"), &img::speed_16x16) {}

void MI_WALL_SPEED::OnChange(size_t) {
    speed_map::set_wall_speeds(value());
}

ScreenSetPrinting::ScreenSetPrinting()
    : BasicScreenMenu(_("Print jobs")) { // REGL-22 : pas « Printing », qui est aussi l'impression en cours
    Item<MI_STEALTH_MODE>().SetIconId(&img::speaker_16x16);
}

ScreenSetHardware::ScreenSetHardware()
    : BasicScreenMenu(_("Hardware")) {
    Item<MI_TOOLHEAD_SETTINGS>().SetIconId(&img::nozzle_16x16);
#if HAS_EXTENDED_PRINTER_TYPE()
    Item<MI_EXTENDED_PRINTER_TYPE>().SetIconId(&img::enclosure_16x16);
#endif
#if HAS_PRINTER_VARIANT()
    Item<MI_PRINTER_VARIANT>().SetIconId(&img::enclosure_16x16);
#endif
#if HAS_15GT_BELTS()
    Item<MI_BELTS_15GT>().SetIconId(&img::belt_16x16);
#endif
#if HAS_EXPANSION_JOINTS_GEN_2()
    Item<MI_EXPANSION_JOINTS_GEN_2>().SetIconId(&img::heatbed_16x16);
#endif
#if HAS_MMU2()
    Item<MI_HW_MMU>().SetIconId(&img::width_16x16);
#endif
#if HAS_SWITCHABLE_HOMING_CALIBRATION()
    Item<MI_AUTO_PRECISE_HOMING_CALIBRATION>().SetIconId(&img::home_shape_16x16);
#endif
    lock();
}

void ScreenSetHardware::lock() {
    lock_all<MI_TOOLHEAD_SETTINGS
#if HAS_EXTENDED_PRINTER_TYPE()
        ,
        MI_EXTENDED_PRINTER_TYPE
#endif
#if HAS_PRINTER_VARIANT()
        ,
        MI_PRINTER_VARIANT
#endif
#if HAS_15GT_BELTS()
        ,
        MI_BELTS_15GT
#endif
#if HAS_EXPANSION_JOINTS_GEN_2()
        ,
        MI_EXPANSION_JOINTS_GEN_2
#endif
#if HAS_MMU2()
        ,
        MI_HW_MMU
#endif
#if HAS_SWITCHABLE_HOMING_CALIBRATION()
        ,
        MI_AUTO_PRECISE_HOMING_CALIBRATION
#endif
#if HAS_WASTEBIN_COUNTER()
        ,
        MI_WASTEBIN
#endif
#if HAS_OD3D_STYLO()
        ,
        MI_PEN_HOLDER
#endif
        >(*this);
}

void ScreenSetHardware::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP) {
        lock();
    }
    BasicScreenMenu::windowEvent(sender, event, param);
}

ScreenSetSafety::ScreenSetSafety()
    : BasicScreenMenu(_("Safety")) {
#if HAS_LOADCELL() && !HAS_INDX()
    Item<MI_STUCK_FILAMENT_DETECTION>().SetIconId(&img::warning_16x16);
#endif
#if HAS_EMERGENCY_STOP()
    Item<MI_EMERGENCY_STOP_ENABLE>().SetIconId(&img::enclosure_16x16);
#endif
    Item<MI_FAN_CHECK>().SetIconId(&img::fan_16x16);
    Item<MI_GCODE_CHECKS>().SetIconId(&img::print_16x16);
    Item<MI_GCODE_VERIFY>().SetIconId(&img::folder_full_16x16);
}

ScreenSetSystem::ScreenSetSystem()
    : BasicScreenMenu(_("System")) {
    Item<MI_LANG_AND_TIME>().SetIconId(&img::language_16x16);
    lock();
}

void ScreenSetSystem::lock() {
    lock_all<MI_LOAD_SETTINGS, MI_CONFIG_EXPORT, MI_CONFIG_IMPORT, MI_DIAGNOSTICS,
#if HAS_E2EE_SUPPORT()
        MI_E2EE,
#endif
        MI_OPEN_FACTORY_RESET>(*this);
}

void ScreenSetSystem::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP) {
        lock();
    }
    BasicScreenMenu::windowEvent(sender, event, param);
}

ScreenSetFilament::ScreenSetFilament()
    : BasicScreenMenu(_("Filament")) {
    Item<MI_FILAMENT_CHANGE_PREHEAT_ALL>().SetIconId(&img::temperature_16x16);
    Item<MI_ASK_COLOR_ON_LOAD>().SetIconId(&img::user_filament_16x16);
    Item<MI_FS_AUTOLOAD>().SetIconId(&img::load_16x16);
#if HAS_CRASH_DETECTION()
    Item<MI_GCODE_INTERRUPTS>().SetIconId(&img::spool_16x16);
#endif
#if HAS_SWITCHABLE_AUTO_RETRACT()
    Item<MI_AUTO_RETRACT_ENABLE>().SetIconId(&img::nozzle_16x16);
#endif
#if HAS_AUTO_RETRACT()
    Item<MI_PRE_NOZZLE_CLEANING_RETRACT>().SetIconId(&img::brush_16x16);
#endif
}

ScreenSetChamber::ScreenSetChamber()
    : BasicScreenMenu(_("Chamber")) {
    Item<MI_LIGHTS>().SetIconId(&img::bulb_16x16);
    Item<MI_CAM_USB_PWR>().SetIconId(&img::camera_16x16);
}

MI_ANIMATIONS::MI_ANIMATIONS()
    : WI_ICON_SWITCH_OFF_ON_t(od3d_store().od3d_animations.get(), _("Animations\nOff: everything appears at once"), &img::animation_16x16) {}

void MI_ANIMATIONS::OnChange(size_t) {
    od3d_store().od3d_animations.set(value());
}

ScreenSetDisplay::ScreenSetDisplay()
    : BasicScreenMenu(_("Display")) {
#if HAS_LEDS()
    Item<MI_LCD_BRIGHTNESS>().SetIconId(&img::sun_16x16);
#endif
#if HAS_LIGHT_DIMMING()
    Item<MI_LIGHTS_DIMMING_MODE>().SetIconId(&img::bulb_16x16);
    Item<MI_LCD_DIMMING_ENABLE>().SetIconId(&img::display_16x16);
#endif
    Item<MI_TIMEOUT>().SetIconId(&img::clock_16x16);
#if HAS_TOUCH()
    Item<MI_ENABLE_TOUCH>().SetIconId(&img::touch_16x16);
#endif
}

ScreenSetSound::ScreenSetSound()
    : BasicScreenMenu(_("Sound"))
    , shown_mode(sound::get_mode()) {
    Item<MI_NOTE_SILENT>().set_is_hidden(shown_mode != SoundMode::silent);
    Item<MI_SOUND_MODE>().SetIconId(&img::speaker_16x16);
}

void ScreenSetSound::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP && sound::get_mode() != shown_mode && !GetFirstDialog()) {
        shown_mode = sound::get_mode(); // une seule fois : la reconstruction a lieu après cet événement
        Screens::Access()->recreate_current();
    }
    BasicScreenMenu::windowEvent(sender, event, param);
}

MI_DIAGNOSTICS::MI_DIAGNOSTICS()
    : MenuLink(N_("Diagnostics\nLogs, crash dump, metrics (support)"), &img::selftest_16x16) {}

void MI_DIAGNOSTICS::click(IWindowMenu &) {
    open_screen<ScreenDiagnostics>();
}

ScreenDiagnostics::ScreenDiagnostics()
    : BasicScreenMenu(_("Diagnostics")) {
    Item<MI_SAVE_DUMP>().SetIconId(&img::warning_16x16);
    Item<MI_LOG_TO_TXT>().SetIconId(&img::folder_full_16x16);
    Item<MI_DEVHASH_IN_QR>().SetIconId(&img::info_16x16);
    Item<MI_METRICS_SETTINGS>().SetIconId(&img::metrics_16x16);
    Item<MI_DISPLAY_BAUDRATE>().SetIconId(&img::speed_16x16);
#if HAS_TOUCH()
    Item<TOUCH_SIG_WORKAROUND>().SetIconId(&img::touch_16x16);
#endif
}

// ---- L'onglet Réglages : les blocs ----

namespace {

    /// Famille de couleur de la tuile d'icône
    enum class Tile : uint8_t {
        neutral,
        heat,
        filament,
        motion,
        network,
    };

    /// Le jeton de la teinte : la page le lit au dessin (le thème change la palette)
    const Color *tile_token(Tile t) {
        switch (t) {
        case Tile::heat:
            return &style::tile_heat;
        case Tile::filament:
            return &style::tile_filament;
        case Tile::motion:
            return &style::tile_motion;
        case Tile::network:
            return &style::tile_network;
        case Tile::neutral:
            break;
        }
        return &style::tile;
    }

    /// Ce que montre un bloc sous son titre
    enum class State : uint8_t {
        hint, ///< un texte fixe (hint)
        calibration, ///< calibrations essentielles à refaire
        mmu, ///< MMU activé ou non
        theme, ///< thème choisi
        sound, ///< mode sonore
        network, ///< interface active et connectée
        language, ///< langue de l'interface
        version, ///< une version à installer, sinon celle du firmware
    };

    struct Block {
        const img::Resource *icon;
        const char *title; ///< msgid : titre court, un ou deux mots
        void (*open)();
        Tile tile;
        State state;
        const char *hint = nullptr; ///< msgid du texte fixe (State::hint)
        bool translated = true; ///< false : le titre tel quel (« MMU »)
    };

    // Dans l'ordre de la grille, 3 par rangée (utils/od3d/inventaire_reglages.py lit cette table)
    constexpr Block block_defs[] = {
        { &img::wizard_16x16, N_("Tuning"), open_screen<ScreenMenuFeatures>, Tile::motion, State::calibration },
        { &img::print_16x16, N_("Print jobs"), open_screen<ScreenSetPrinting>, Tile::heat, State::hint, N_("Start, speed") },
        { &img::spool_16x16, N_("Filament"), open_screen<ScreenSetFilament>, Tile::filament, State::hint, N_("Materials") },
#if HAS_MMU2()
        { &img::finda_16x16, "MMU", open_screen<ScreenMenuMMUSettings>, Tile::filament, State::mmu, nullptr, false },
#endif
        { &img::nozzle_16x16, N_("Hardware"), open_screen<ScreenSetHardware>, Tile::motion, State::hint, N_("Head, plate") },
        { &img::padlock_16x16, N_("Safety"), open_screen<ScreenSetSafety>, Tile::heat, State::hint, N_("Crashes, door") },
        { &img::enclosure_16x16, N_("Chamber"), open_screen<ScreenSetChamber>, Tile::heat, State::hint, N_("Air, lights") },
        { &img::display_16x16, N_("Display"), open_screen<ScreenSetDisplay>, Tile::neutral, State::theme }, // son icône : la maison est l'accueil
        { &img::music_16x16, N_("Sound"), open_screen<ScreenSetSound>, Tile::neutral, State::sound },
        { &img::lan_16x16, N_("Network"), open_screen<ScreenMenuNetwork>, Tile::network, State::network },
        { &img::settings_16x16, N_("System"), open_screen<ScreenSetSystem>, Tile::neutral, State::language },
        { &img::info_16x16, N_("Info"), open_screen<ScreenMenuInfo>, Tile::neutral, State::version },
    };
    static_assert(std::size(block_defs) <= SettingsModel::max_blocks, "12 blocs au plus : la grille ne défile pas");

    /// Langues compilées (screen_menu_languages.hpp) : leur nom dans leur langue
    string_view_utf8 language_name() {
        static constexpr std::pair<const char *, const char *> names[] {
            { "en", "English" },
            { "cs", "Čeština" },
            { "de", "Deutsch" },
            { "es", "Español" },
            { "fr", "Français" },
            { "it", "Italiano" },
            { "pl", "Polski" },
        };
        const uint16_t code = LangEEPROM::getInstance().getLanguage();
        for (const auto &[c, name] : names) {
            if (code == Translations::MakeLangCode(c)) {
                return string_view_utf8::MakeCPUFLASH(name);
            }
        }
        return string_view_utf8::MakeCPUFLASH("English");
    }

    constexpr int16_t state_w = ui::tile_text(settings_block(0)).Width();

    /// Valeur d'état du bloc, dans buffer, coupée à la largeur d'un bloc. Rend son ton : warning quand des calibrations sont à faire
    style::Tone fill_state(const Block &b, std::span<char> buffer) {
        buffer[0] = '\0';
        string_view_utf8 label;
        switch (b.state) {
        case State::hint:
            label = b.hint ? _(b.hint) : string_view_utf8();
            break;
        case State::calibration: {
#if HAS_MANUAL_BELT_TUNING() && HAS_INPUT_SHAPER_CALIBRATION()
            const uint32_t mask = calib_registry::proposed(calib_assistant::context(), calib_assistant::records()) & calib_registry::essential_mask();
            if (const int n = std::popcount(mask)) {
                ui::copy_tr(buffer, N_("%d to do"), n);
                text::ellipsize(buffer, state_w);
                return style::Tone::warning;
            }
            label = _("Up to date");
#endif
            break;
        }
        case State::mmu:
#if HAS_MMU2() // INDX : pas de bloc MMU
            label = config_store().mmu2_enabled.get() ? _("Enabled") : _("Disabled");
#endif
            break;
        case State::theme:
            label = theme_name();
            break;
        case State::sound: {
            static constexpr const char *modes[] { N_("Once"), N_("Loud"), N_("Silent"), N_("Assist") };
            const size_t mode = size_t(sound::get_mode());
            label = _(modes[mode < std::size(modes) ? mode : 0]);
            break;
        }
        case State::network: {
            const uint32_t id = netdev_get_active_id();
            if (netdev_get_status(id) != NETDEV_NETIF_UP) {
                label = _("Offline");
            } else {
                label = string_view_utf8::MakeCPUFLASH(id == NETDEV_ETH_ID ? "Ethernet" : "Wi-Fi");
            }
            break;
        }
        case State::language:
            label = language_name();
            break;
        case State::version:
            if (to_install(update::status().state)) {
                ui::copy_tr(buffer, N_("To install"));
                text::ellipsize(buffer, state_w);
                return style::Tone::warning;
            }
            own_version(buffer);
            return style::Tone::neutral;
        }
        label.copyToRAM(buffer.data(), buffer.size());
        text::ellipsize(buffer, state_w);
        return style::Tone::neutral;
    }

} // namespace

size_t ScreenSettings::block_count() {
    return std::size(block_defs);
}

ScreenSettings::ScreenSettings()
    : ui::PageScreen(true, ui::paint<SettingsModel, draw_settings>, &model, &model.chrome, style::page_area)
    , header(this, ui::tr(N_("Settings")), true)
    , zones(this, settings_block)
    , tabs(this, TabBar::Tab::settings) {
    model.count = uint8_t(block_count());
    for (size_t i = 0; i < SettingsModel::max_blocks; ++i) {
        if (i >= block_count()) {
            zones[i].Hide(); // sans MMU : 11 blocs
            continue;
        }
        const Block &b = block_defs[i];
        SettingsModel::Block &shown = model.blocks[i];
        shown.icon = b.icon;
        shown.tile = tile_token(b.tile);
        shown.title = b.translated ? ui::tr(b.title) : ui::raw(b.title);
        shown.tone = fill_state(b, states[i]);
        shown.state = ui::raw(states[i].data());
    }
    zones[0].SetFocus();
}

void ScreenSettings::refresh_states() {
    for (size_t i = 0; i < block_count(); ++i) {
        if (block_defs[i].state != State::network && block_defs[i].state != State::version) {
            continue;
        }
        std::array<char, 24> now {};
        model.blocks[i].tone = fill_state(block_defs[i], now);
        if (strcmp(now.data(), states[i].data()) != 0) {
            states[i] = now; // model.blocks[i].state la montre
            zones[i].Invalidate(); // marque sa place
        }
    }
}

void ScreenSettings::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    // Appui long : les réglages expérimentaux de Prusa (pas, courants, sens des moteurs), comme son menu Réglages (au lieu
    // de fermer l'écran) ; pas pendant une impression (revue de UI-32)
    if (event == GUI_event_t::HELD_RELEASED && !GetFirstDialog()) {
        if (marlin_client::is_printing()) {
            ui::say_print_lock();
        } else {
            open_screen<ScreenMenuExperimentalSettings>();
        }
        return;
    }
    if (event == GUI_event_t::LOOP) {
        refresh_states();
    }
    // Un bloc touché ou cliqué : sa liste
    if (event == GUI_event_t::CHILD_CLICK) {
        if (const size_t tag = reinterpret_cast<uintptr_t>(param); tag < block_count()) {
            block_defs[tag].open();
            return;
        }
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

} // namespace od3d
