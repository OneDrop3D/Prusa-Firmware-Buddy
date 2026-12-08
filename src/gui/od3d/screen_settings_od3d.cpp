/// @file
#include "screen_settings_od3d.hpp"

#include "widgets_od3d.hpp"

#include <config_store/store_instance.hpp>
#include <feature/od3d/heat_soak_od3d.hpp>
#include <img_resources.hpp>
#include "menu_items_od3d.hpp"
#include "text_od3d.hpp"
#include "theme_od3d.hpp"

#include <bit>
#include <span>
#include <cstdio>
#include <cstring>
#include <feature/od3d/store_od3d.hpp>
#include <language_eeprom.hpp>
#include <netdev.h>
#include <ScreenHandler.hpp>
#include <screen_menu_experimental_settings.hpp>
#include <screen_menu_hardware.hpp>
#include <screen_menu_info.hpp>
#include <screen_menu_lang_and_time.hpp>
#include <screen_menu_network.hpp>
#include <screen_menu_system.hpp>
#include <sound.hpp>
#include <translator.hpp>
#include <version/version.hpp>
#if HAS_MANUAL_BELT_TUNING() && HAS_INPUT_SHAPER_CALIBRATION()
    #include <feature/od3d/calib_assistant_od3d.hpp>
#endif

namespace od3d {

// Vaut dès la prochaine attente (M190, `G29 G`, M109)
MI_HEAT_SOAK_BED::MI_HEAT_SOAK_BED()
    : WI_ICON_SWITCH_OFF_ON_t(!(od3d_store().od3d_heat_soak_off.get() & heat_soak::bed_off), _("Bed heat soak\nOff: faster, uneven 1st layer"), &img::heatbed_16x16) {}

void MI_HEAT_SOAK_BED::OnChange(size_t) {
    od3d_store().od3d_heat_soak_off.set(heat_soak::with(od3d_store().od3d_heat_soak_off.get(), heat_soak::bed_off, !value()));
}

MI_HEAT_SOAK_NOZZLE::MI_HEAT_SOAK_NOZZLE()
    : WI_ICON_SWITCH_OFF_ON_t(!(od3d_store().od3d_heat_soak_off.get() & heat_soak::nozzle_off), _("Nozzle settle wait\nOff: no 5 s pause at each heat-up"), &img::nozzle_16x16) {}

void MI_HEAT_SOAK_NOZZLE::OnChange(size_t) {
    od3d_store().od3d_heat_soak_off.set(heat_soak::with(od3d_store().od3d_heat_soak_off.get(), heat_soak::nozzle_off, !value()));
}

ScreenSetPrinting::ScreenSetPrinting()
    : BasicScreenMenu(_("Printing")) {}

ScreenSetFilament::ScreenSetFilament()
    : BasicScreenMenu(_("Filament")) {}

#if HAS_MMU2()
ScreenSetMMU::ScreenSetMMU()
    : BasicScreenMenu(string_view_utf8::MakeCPUFLASH("MMU")) {}
#endif

ScreenSetChamber::ScreenSetChamber()
    : BasicScreenMenu(_("Chamber")) {}

ScreenSetDisplay::ScreenSetDisplay()
    : BasicScreenMenu(_("Display")) {}

ScreenSetSound::ScreenSetSound()
    : BasicScreenMenu(_("Sound")) {}

MI_DIAGNOSTICS::MI_DIAGNOSTICS()
    : IWindowMenuItem(_("Diagnostics\nLogs, crash dump, metrics (support)"), &img::selftest_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_DIAGNOSTICS::click(IWindowMenu &) {
    open_screen<ScreenDiagnostics>();
}

ScreenDiagnostics::ScreenDiagnostics()
    : BasicScreenMenu(_("Diagnostics")) {}

MI_THEME::MI_THEME()
    : MenuItemSelectMenu(_("Theme")) {
    set_current_item(int(theme::from_stored(od3d_store().od3d_theme.get())));
}

int MI_THEME::item_count() const {
    return int(theme::Id::count);
}

string_view_utf8 MI_THEME::build_item_text(int index, StringViewUtf8ParamBase &) const {
    const theme::Theme &t = theme::get(theme::Id(index));
    return t.translated ? _(t.name) : string_view_utf8::MakeCPUFLASH(t.name); // écuries : leur nom, sans traduction
}

bool MI_THEME::on_item_selected(const OnItemSelectedArgs &args) {
    od3d_store().od3d_theme.set(uint8_t(args.new_index));
    theme::apply(theme::Id(args.new_index));
    chrome::forget_all(); // le retour et les températures à l'écran sont dans l'ancien thème : à repeindre
    // Les fenêtres gardent les couleurs de leur construction : le menu est recréé, au prochain tour, dans le thème choisi
    Screens::Access()->close_screen();
    Screens::Access()->Open(ScreenFactory::Screen<ScreenSetDisplay>);
    return true;
}

// ---- L'onglet Réglages : les blocs ----

namespace {

    /// Famille de couleur de la tuile d'icône (lue dans la palette du thème à la construction de l'écran)
    enum class Tile : uint8_t {
        neutral,
        heat,
        filament,
        motion,
        network,
    };

    Color tile_color(Tile t) {
        switch (t) {
        case Tile::heat:
            return style::tile_heat;
        case Tile::filament:
            return style::tile_filament;
        case Tile::motion:
            return style::tile_motion;
        case Tile::network:
            return style::tile_network;
        case Tile::neutral:
            break;
        }
        return style::tile;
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
        version, ///< version du firmware
    };

    struct Block {
        const img::Resource *icon;
        const char *title; ///< msgid : titre court, un ou deux mots
        Card::Action open;
        Tile tile;
        State state;
        const char *hint = nullptr; ///< msgid du texte fixe (State::hint)
        bool translated = true; ///< false : le titre tel quel (« MMU »)
    };

    // Dans l'ordre de la grille, 3 par rangée (utils/od3d/inventaire_reglages.py lit cette table)
    constexpr Block block_defs[] = {
        { &img::wizard_16x16, N_("Tuning"), open_screen<ScreenMenuFeatures>, Tile::motion, State::calibration },
        { &img::print_16x16, N_("Printing"), open_screen<ScreenSetPrinting>, Tile::heat, State::hint, N_("Functions") },
        { &img::spool_16x16, N_("Filament"), open_screen<ScreenSetFilament>, Tile::filament, State::hint, N_("Presets") },
#if HAS_MMU2()
        { &img::finda_16x16, "MMU", open_screen<ScreenSetMMU>, Tile::filament, State::mmu, nullptr, false },
#endif
        { &img::nozzle_16x16, N_("Hardware"), open_screen<ScreenMenuHardware>, Tile::motion, State::hint, N_("Head, nozzle") },
        { &img::enclosure_16x16, N_("Chamber"), open_screen<ScreenSetChamber>, Tile::heat, State::hint, N_("Air, lights") },
        { &img::home_shape_16x16, N_("Display"), open_screen<ScreenSetDisplay>, Tile::neutral, State::theme },
        { &img::music_16x16, N_("Sound"), open_screen<ScreenSetSound>, Tile::neutral, State::sound },
        { &img::lan_16x16, N_("Network"), open_screen<ScreenMenuNetwork>, Tile::network, State::network },
        { &img::language_16x16, N_("Language"), open_screen<ScreenMenuLangAndTime>, Tile::network, State::language },
        { &img::settings_16x16, N_("System"), open_screen<ScreenMenuSystem>, Tile::neutral, State::hint, N_("Diagnostics") },
        { &img::info_16x16, N_("Info"), open_screen<ScreenMenuInfo>, Tile::neutral, State::version },
    };
    static_assert(std::size(block_defs) <= layout::max_blocks, "12 blocs au plus : la grille ne défile pas");

    constexpr Block placeholder { &img::settings_16x16, "", nullptr, Tile::neutral, State::hint, nullptr, false };

    const Block &def(size_t i) {
        return i < std::size(block_defs) ? block_defs[i] : placeholder;
    }

    string_view_utf8 title_of(const Block &b) {
        return b.translated ? _(b.title) : string_view_utf8::MakeCPUFLASH(b.title);
    }

    /// Langues compilées (screen_menu_languages.hpp) : leur nom dans leur langue
    string_view_utf8 language_name() {
        static constexpr std::pair<const char *, const char *> names[] {
            { "en", "English" }, { "cs", "Čeština" }, { "de", "Deutsch" }, { "es", "Español" }, { "fr", "Français" }, { "it", "Italiano" }, { "pl", "Polski" },
        };
        const uint16_t code = LangEEPROM::getInstance().getLanguage();
        for (const auto &[c, name] : names) {
            if (code == Translations::MakeLangCode(c)) {
                return string_view_utf8::MakeCPUFLASH(name);
            }
        }
        return string_view_utf8::MakeCPUFLASH("English");
    }

    /// Valeur d'état du bloc, dans buffer ; 12 caractères au plus (la largeur d'un bloc en petite police)
    void fill_state(const Block &b, std::span<char> buffer) {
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
                StringViewUtf8Parameters<4> params;
                _("%d to do").formatted(params, n).copyToRAM(buffer.data(), buffer.size());
                text::ellipsize(buffer.data(), 12);
                return;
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
        case State::theme: {
            const theme::Theme &t = theme::get(theme::from_stored(od3d_store().od3d_theme.get()));
            label = t.translated ? _(t.name) : string_view_utf8::MakeCPUFLASH(t.name);
            break;
        }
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
            snprintf(buffer.data(), buffer.size(), "%d.%d.%d", int(version::project_version_major), int(version::project_version_minor), int(version::project_version_patch));
            return;
        }
        label.copyToRAM(buffer.data(), buffer.size());
        text::ellipsize(buffer.data(), 12);
    }

} // namespace

size_t ScreenSettings::block_count() {
    return std::size(block_defs);
}

ScreenSettings::ScreenSettings()
    : ScreenSettings(std::make_index_sequence<layout::max_blocks>()) {}

template <size_t... I>
ScreenSettings::ScreenSettings(std::index_sequence<I...>)
    : Screen(true)
    , header(this, _("Settings"), true)
    , blocks { IconCard(this, layout::settings_block(I), def(I).open, *def(I).icon, tile_color(def(I).tile), title_of(def(I)), {})... }
    , tabs(this, TabBar::Tab::settings) {
    for (size_t i = 0; i < layout::max_blocks; ++i) {
        if (i >= block_count()) {
            blocks[i].Hide(); // sans MMU : 11 blocs
            continue;
        }
        fill_state(block_defs[i], states[i]);
        blocks[i].set_subtitle(string_view_utf8::MakeRAM(states[i].data()));
    }
    blocks[0].SetFocus();
}

void ScreenSettings::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    // Appui long : les réglages expérimentaux de Prusa, comme son menu Réglages (au lieu de fermer l'écran)
    if (event == GUI_event_t::HELD_RELEASED && !GetFirstDialog()) {
        open_screen<ScreenMenuExperimentalSettings>();
        return;
    }
    Screen::windowEvent(sender, event, param);
}

} // namespace od3d
