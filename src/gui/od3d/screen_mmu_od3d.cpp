/// @file
#include "screen_mmu_od3d.hpp"
#include "gesture_od3d.hpp"
#include "layout_od3d.hpp"
#include "menu_items_od3d.hpp"
#include "menu_od3d.hpp"
#include "op_status_gui_od3d.hpp"

#include "spool_sheet_od3d.hpp"

#include <common/marlin_vars.hpp>
#include <cstdio>
#include <cstring>
#include <feature/prusa/MMU2/mmu2_state.h>
#include <marlin_client.hpp>
#include <timing.h>
#include <i18n.h>
#include <img_resources.hpp>
#include <algorithm>
#include <iterator>
#include <option/has_mmu2.h>
#if HAS_MMU2() // INDX (IG-03) : l'étagère seule, sans les écrans du MMU
    #include "screen_pa_od3d.hpp"
    #include <feature/od3d/filament_memory_math_od3d.hpp>
    #include <feature/od3d/hand_temps_od3d.hpp>
    #include <feature/od3d/preset_priority_od3d.hpp>
    #include <feature/od3d/spool_assign_od3d.hpp>
    #include <feature/od3d/spool_remap_od3d.hpp>
    #include <gcode_info.hpp>
    #include <gui/screen/screen_menu_virtual.hpp>
    #include <numeric_input_config_common.hpp>
    #include <utils/string_builder.hpp>
    #include <feature/od3d/mmu_flash_od3d.hpp>
    #include <feature/od3d/mmu_rub_od3d.hpp>
    #include <feature/od3d/mmu_speed_od3d.hpp>
    #include <feature/od3d/ptfe_od3d.hpp>
    #include <feature/prusa/MMU2/mmu2_mk4.h>
#endif

namespace od3d {

namespace {

    using atelier::Op;

    static_assert(VirtualToolIndex::count <= ShelfModel::max_cards, "une carte de l'étagère par outil");

    /// Demande du choix d'une bobine (open_slot_pick), lue par l'écran à sa création
    struct PickRequest {
        string_view_utf8 title;
        string_view_utf8 help;
        uint8_t focus = 0;
        SlotPick pick = nullptr;
        const SpoolPair *pair = nullptr;
    };
    PickRequest pick_request;

    // Raccourcis de l'étagère (ShelfModel::tag_shortcut0 + n)
    enum Shortcut : uint8_t {
#if HAS_MMU2()
        cut_preload_all,
        cut_motors,
        cut_pressure_advance,
        cut_settings,
        cut_info,
        cut_unload,
#else
        cut_filament, ///< INDX : le menu Filament de Prusa
#endif
        cut_count,
    };
    static_assert(cut_count == ShelfModel::max_shortcuts || cut_count == 1, "une grille sans trou");

    bool mmu_ready() {
        const auto state = MMU2::xState(marlin_vars().mmu2_state.get());
        return state != MMU2::xState::Connecting && state != MMU2::xState::Bootloader;
    }

#if HAS_MMU2()
    /// MMU inactif : coupé dans les réglages (attendre n'y change rien) ou pas encore prêt (audit du 22/12, n° 91)
    const char *mmu_why() {
        return atelier::mmu_enabled() ? ui::why::mmu : ui::why::mmu_off;
    }

    /// Emplacement de la tuile « Press. adv. » (F4) : celui de la buse, sinon le premier qui a une matière
    std::optional<uint8_t> pa_slot() {
        if (const auto tool = VirtualToolIndex::currently_selected_opt()) {
            return tool->to_raw();
        }
        for (uint8_t i = 0; i < VirtualToolIndex::count; ++i) {
            if (FilamentType::for_tool(VirtualToolIndex::from_raw(i))) {
                return i;
            }
        }
        return std::nullopt;
    }
#endif

    /// Un élément désactivé ne garde pas le focus : le premier élément actif le prend (le retour de l'en-tête)
    void keep_focus(window_frame_t &screen) {
        if (window_t *focused = screen.get_focused_child_window(); !focused || !focused->IsEnabled()) {
            if (window_t *first = screen.GetFirstEnabledSubWin()) {
                first->SetFocus();
            }
        }
    }

    /// La carte de l'emplacement index telle qu'elle est : bobine, matière, et le reste (« ~800 g ») ou le nom de la
    /// couleur, chargée aussi : c'est elle qu'on regarde pour savoir s'il en reste assez
    ShelfModel::Card read_card(uint8_t index, bool ready) {
        const Slot s = Slot::read(index);
        ShelfModel::Card k {
            .look = s.look,
            .material = s.material,
            .tone = s.low ? style::Tone::warning : s.loaded ? style::Tone::accent // DESIGN-39 : bientôt vide d'abord, comme l'accueil
                                                            : style::Tone::neutral,
            .loaded = s.loaded,
            .enabled = s.enabled && ready,
        };
        std::array<char, 16> buf;
        Color color;
        Slot unloaded = s; // sinon « Chargé » : l'anneau et la barre le disent, la carte garde le reste
        unloaded.loaded = false;
        atelier::slot_state(unloaded, index, buf, color).copyToRAM(k.state);
        return k;
    }

    /// Choix pour un outil du fichier (« Bobines ») : seules les bobines de la même matière que la sienne ; les autres
    /// sont éteintes d'emblée (remap_to le vérifie encore)
    bool pick_fits([[maybe_unused]] uint8_t index) {
#if HAS_MMU2()
        const uint8_t from = pick_request.focus;
        return !pick_request.pair || index == from
            || (from < spool_assign::slots && spool_assign::same_material(spool_assign::read_spool(from), spool_assign::read_spool(index)));
#else
        return true;
#endif
    }

    const char *card_why(bool ready, bool fits) {
        return !ready ? ui::why::mmu : fits ? ui::why::other : N_("Not the same\nmaterial");
    }

    /// La bobine de l'opération en cours tourne, puis s'arrête, aussi pendant qu'une fiche est ouverte
    void turn_spool(ui::PageScreen &screen, const ShelfModel &m, bool pick) {
        const op_status::Sample &op = op_status::now();
        const bool turns = op.active && op.slot < m.tools;
        motion::turn(screen.moves(), turns ? shelf::card(pick, m.shortcut_count, m.tools, op.slot, m.pair) : Rect16(), turns ? motion::spool_way(op.phase) : 0);
    }

    /// Relit les cartes : celle qui change est repeinte, sa cible suit (inactive : elle passe le focus)
    template <size_t N>
    void update_cards(ui::PageScreen &screen, ShelfModel &m, ui::Zones<N> &zones, bool pick) {
        const bool ready = mmu_ready();
        for (uint8_t i = 0; i < m.tools; ++i) {
            const bool fits = !pick || pick_fits(i);
            const ShelfModel::Card k = read_card(i, ready && fits);
            if (k == m.cards[i]) {
                continue;
            }
            m.cards[i] = k;
            zones[i].enable(k.enabled, card_why(ready, fits));
            screen.mark(style::with_ring(shelf::card(pick, m.shortcut_count, m.tools, i, m.pair)));
        }
    }

    /// Focus de départ : la carte voulue, sinon l'emplacement chargé, sinon la première bobine utilisable
    template <size_t N>
    void first_focus(window_frame_t &screen, const ShelfModel &m, ui::Zones<N> &zones, uint8_t wanted) {
        if (wanted < m.tools && m.cards[wanted].enabled) {
            zones[wanted].SetFocus();
            return;
        }
        for (const bool loaded : { true, false }) {
            for (uint8_t i = 0; i < m.tools; ++i) {
                if (m.cards[i].enabled && (m.cards[i].loaded || !loaded)) {
                    zones[i].SetFocus();
                    return;
                }
            }
        }
        keep_focus(screen);
    }

} // namespace

// ---- Étagère ----

ScreenMMU::ScreenMMU()
    : ui::PageScreen(true, ui::paint<ShelfModel, draw_shelf>, &model, &model.chrome, style::page_area)
    // DESIGN-23 : le nom de l'onglet, MMU ou non (Réglages › MMU est une autre page)
    , header(this, ui::tr(N_("Workshop")), true)
    , zones(this, [](uint8_t i) { return i < ShelfModel::max_cards ? shelf::card(false, cut_count, atelier::visible_tools(), i) : shelf::shortcut(std::min<uint8_t>(i - ShelfModel::max_cards, cut_count - 1), cut_count); })
    , bare_ms(ticks_ms())
    , tabs(this, TabBar::Tab::workshop) {
    model.tools = std::clamp<uint8_t>(atelier::visible_tools(), 1, ShelfModel::max_cards);
    const bool ready = mmu_ready();
    for (uint8_t i = 0; i < ShelfModel::max_cards; ++i) {
        if (i >= model.tools) {
            zones[i].Hide(); // outil absent (MMU désactivé, têtes de l'INDX non montées)
            continue;
        }
        model.cards[i] = read_card(i, ready);
        zones[i].enable(model.cards[i].enabled, ready ? ui::why::other : ui::why::mmu);
    }
#if HAS_MMU2()
    model.shortcuts[cut_preload_all] = { &img::load_16x16, &style::tile_motion, ui::tr(N_("Preload")), ui::tr(N_("All slots")) };
    model.shortcuts[cut_motors] = { &img::move_16x16, &style::tile_motion, ui::tr(N_("Motors")) };
    model.shortcuts[cut_pressure_advance] = { &img::metrics_16x16, &style::tile_filament, ui::tr(N_("Press. adv.")) };
    model.shortcuts[cut_settings] = { &img::settings_16x16, &style::tile, ui::tr(N_("Setup")), ui::raw("MMU") }; // comme la page qu'elle ouvre (« Réglages MMU ») ; « Einstellungen » ne tient pas ici
    model.shortcuts[cut_info] = { &img::info_16x16, &style::tile, ui::tr(N_("MMU info")) };
    model.shortcuts[cut_unload] = { &img::nozzle_16x16, &style::tile_heat, ui::tr(N_("Unload")), ui::raw(unload_text.data()) };
#else
    // INDX : Charger tout, Décharger tout, Changer tout, les têtes une à une (menu de Prusa)
    model.shortcuts[cut_filament] = { &img::spool_16x16, &style::tile_filament, ui::tr(N_("Filament")) };
#endif
    model.shortcut_count = cut_count;
    for (uint8_t i = cut_count; i < ShelfModel::max_shortcuts; ++i) {
        zones[ShelfModel::tag_shortcut0 + i].Hide();
    }
#if HAS_MMU2()
    enable_shortcut(cut_pressure_advance, pa_slot().has_value(), ui::why::choose_filament); // F4 : l'écran du PA (« Mesurer » charge la bobine)
#endif
    update();
    first_focus(*this, model, zones, ShelfModel::max_cards);
}

void ScreenMMU::enable_shortcut(uint8_t i, bool on, const char *reason) {
    model.shortcuts[i].enabled = on;
    zones[ShelfModel::tag_shortcut0 + i].enable(on, reason); // repeinte si elle change
}

uint8_t ScreenMMU::loaded_card() const {
    return uint8_t(std::find_if(model.cards.begin(), model.cards.begin() + model.tools, [](const ShelfModel::Card &k) { return k.loaded; }) - model.cards.begin());
}

void ScreenMMU::update() {
    turn_spool(*this, model, false);
    if (GetFirstDialog()) {
        bare_ms = ticks_ms();
        return; // la fiche est ouverte : ne pas lui prendre le focus
    }
    update_cards(*this, model, zones, false);
#if HAS_MMU2()
    // MMU-6 : seulement les emplacements qui ont une matière (atelier::run) : aucun, rien à précharger
    bool any_spool = false;
    for (const VirtualToolIndex t : VirtualToolIndex::all()) {
        any_spool = any_spool || (t.is_enabled() && FilamentType::for_tool(t));
    }
    enable_shortcut(cut_preload_all, any_spool && atelier::mmu_active() && atelier::machine_free() && !atelier::filament_in_nozzle(), // MMU-1
        !atelier::can_run() ? ui::why::printing : !atelier::mmu_active() ? mmu_why()
            : atelier::filament_in_nozzle()                              ? ui::why::in_nozzle
            : any_spool                                                  ? ui::why::busy
                                                                         : ui::why::choose_filament);
    enable_shortcut(cut_pressure_advance, pa_slot().has_value(), ui::why::choose_filament);
    // « Décharger » la bobine de la buse, celle que l'anneau montre : les conditions du bouton de sa fiche
    const uint8_t loaded = loaded_card();
    const bool any_loaded = loaded < model.tools, reachable = any_loaded && spool_reachable(loaded);
    if (loaded != named) {
        named = loaded;
        StringViewUtf8Parameters<4> params;
        if (any_loaded && model.tools == 1) {
            strlcpy(unload_text.data(), model.cards[loaded].material.data(), unload_text.size()); // une seule bobine n'a pas de numéro
        } else {
            (any_loaded ? _("Spool %d").formatted(params, loaded + 1) : _("No spool")).copyToRAM(unload_text);
        }
        mark(shelf::shortcut(cut_unload, cut_count));
    }
    enable_shortcut(cut_unload, reachable && atelier::machine_free(), !atelier::can_run() ? ui::why::printing : !any_loaded ? N_("No spool in\nthe nozzle")
            : reachable                                                                                                     ? ui::why::busy
                                                                                                                            : ui::why::mmu);
#else
    // INDX : le menu Filament de Prusa (charger, décharger, changer tout) n'a pas de garde : pas pendant une impression
    enable_shortcut(cut_filament, atelier::can_run(), ui::why::printing);
#endif
    keep_focus(*this);
}

void ScreenMMU::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::HELD_RELEASED:
        if (GetFirstDialog()) {
            return; // l'appui long ferme la fiche, pas l'étagère
        }
        break;

    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::CHILD_CLICK: {
        const uint8_t tag = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        if (tag < model.tools) {
            open_sheet(tag, ui::paint<ShelfModel, draw_shelf>, &model); // l'étagère dans les coins de la fiche
            return;
        }
#if HAS_MMU2()
        if (const int cut = tag - ShelfModel::tag_shortcut0; (cut == cut_preload_all || cut == cut_unload) && ticks_diff(ticks_ms(), bare_ms) < gesture::double_tap_ms) {
            return; // « Décharger » est à la place d'« Annuler » de l'écran d'avant : un double toucher sortait la bobine
        }
#endif
        switch (tag - ShelfModel::tag_shortcut0) {
#if HAS_MMU2()
        case cut_preload_all:
            atelier::run(Op::preload_all, 0);
            break;
        case cut_motors:
            open_screen<ScreenMMUMotors>();
            break;
        case cut_pressure_advance:
            if (const auto slot = pa_slot()) {
                open_pa(*slot);
            }
            break;
        case cut_settings:
            open_screen<ScreenMenuMMUSettings>();
            break;
        case cut_info:
            open_screen<ScreenMenuMMUInfo>();
            break;
        case cut_unload:
            if (const uint8_t slot = loaded_card(); slot < model.tools) {
                atelier::run(Op::unload, slot); // vérifie encore tout, comme depuis la fiche
            }
            break;
#else
        case cut_filament:
            open_filament_menu(); // la garde du nettoyeur (IF-01) avant
            break;
#endif
        default:
            break;
        }
        return;
    }

    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

// ---- Choix d'une bobine ----

void open_slot_pick(const string_view_utf8 &title, const string_view_utf8 &help, uint8_t focus, SlotPick pick, const SpoolPair *pair) {
    pick_request = { title, help, focus, pick, pair };
    open_screen<ScreenSlotPick>();
}

ScreenSlotPick::ScreenSlotPick()
    : ui::PageScreen(true, ui::paint<ShelfModel, draw_shelf>, &model, &model.chrome, style::page_area)
    , header(this, pick_request.title, true)
    , zones(this, [](uint8_t i) { return shelf::card(true, cut_count, atelier::visible_tools(), i, pick_request.pair); })
    , tabs(this, section_tab()) {
    model.tools = std::clamp<uint8_t>(atelier::visible_tools(), 1, ShelfModel::max_cards);
    model.shortcut_count = cut_count;
    model.help = ui::of(pick_request.help);
    model.pair = pick_request.pair;
    const bool ready = mmu_ready();
    for (uint8_t i = 0; i < ShelfModel::max_cards; ++i) {
        if (i >= model.tools) {
            zones[i].Hide();
            continue;
        }
        const bool fits = pick_fits(i);
        model.cards[i] = read_card(i, ready && fits);
        zones[i].enable(model.cards[i].enabled, card_why(ready, fits));
    }
    // La carte demandée (le dernier choix), sinon la première utilisable
    first_focus(*this, model, zones, pick_request.focus);
}

void ScreenSlotPick::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::CHILD_CLICK) {
        const uintptr_t tag = reinterpret_cast<uintptr_t>(param);
        if (tag < model.tools && pick_request.pick && pick_request.pick(uint8_t(tag))) {
            Screens::Access()->close_screen();
        }
        return;
    }
    if (event == GUI_event_t::LOOP) {
        turn_spool(*this, model, true);
        if (!GetFirstDialog()) { // sous la question, le focus reste à la question
            update_cards(*this, model, zones, true);
            keep_focus(*this);
        }
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

#if HAS_MMU2() // les moteurs, les réglages et les infos du MMU
// ---- Paramètres › « Bobines » : la couleur du fichier et la bobine de chaque outil ; changées avant le 1er chargement ----

namespace {

    uint8_t remap_tool = 0; ///< outil du fichier dont on choisit la bobine
    SpoolPair remap_pair; ///< ce qu'il demande et sa bobine, sous les cartes du choix

    /// Les outils que le fichier emploie ; rend leur nombre
    uint8_t file_tools(std::array<uint8_t, SpoolMapModel::max> &tools) {
        static_assert(SpoolMapModel::max == spool_assign::slots);
        uint8_t count = 0;
        for (const auto tool : GcodeToolIndex::all()) {
            if (GCodeInfo::getInstance().get_extruder_info(tool).used()) {
                tools[count++] = tool.to_raw();
            }
        }
        return count;
    }

    /// « orange », ou « pas de couleur » : dit, jamais inventé
    void colour_text(std::span<char> out, spool_assign::Family family) {
        if (family == spool_assign::Family::unknown) {
            ui::copy_tr(out, N_("No color"));
        } else {
            atelier::family_name(out, family);
            text::capitalize(out.data());
        }
    }

    SpoolPair read_pair(uint8_t tool) {
        constexpr const char *dot = " \xC2\xB7 ";
        const GCodeInfo::ExtruderInfo &info = GCodeInfo::getInstance().get_extruder_info(GcodeToolIndex::from_raw(tool));
        const spool_assign::Tool asked { .material = info.filament_name.data(), .need_g = 1, .family = spool_assign::file_family(tool, info.extruder_colour) };
        SpoolPair p { .file = spool_assign::file_colour(tool, info.extruder_colour) };
        StringViewUtf8Parameters<4> params;
        StringBuilder sb(p.tool);
        sb.append_string_view(_("Tool %d").formatted(params, tool + 1));
        if (asked.material[0]) {
            sb.append_string(dot);
            sb.append_string(asked.material);
        }
        colour_text(p.asked, asked.family);
        if (const uint8_t s = spool_assign::current_order()[tool]; s < spool_assign::slots) {
            const Slot slot = Slot::read(s);
            const spool_assign::Spool spool = spool_assign::read_spool(s);
            p.look = slot.look;
            snprintf(p.slot.data(), p.slot.size(), "%d%s%s", s + 1, dot, slot.material.data());
            if (slot.look.filament) {
                colour_text(p.name, spool.family);
            }
            // Une autre matière, ou une autre couleur, comme « Avant l'impression » (audit du 22/12, n° 79)
            p.warn = slot.look.filament && (!filament_memory::material_fits(asked.material, spool.material.data()) || spool_assign::wrong_colour(asked, spool));
        }
        return p;
    }

    /// Choix d'une bobine : la demande part ; Marlin l'applique, ou op_status::gui_step dit qu'il est trop tard
    bool remap_to(uint8_t slot) {
        const uint8_t from = spool_assign::current_order()[remap_tool];
        if (slot != from) {
            if (from >= spool_assign::slots || !spool_assign::same_material(spool_assign::read_spool(from), spool_assign::read_spool(slot))) {
                spool_remap::refuse(spool_remap::Refusal::other_material); // le choix reste ouvert
                return false;
            }
            spool_remap::request(remap_tool, slot);
        }
        return true;
    }

} // namespace

MI_SPOOL_REMAP::MI_SPOOL_REMAP()
    : MenuLink(N_("Spools\nFile colors, chosen spools"), &img::spool_16x16) {
    std::array<uint8_t, SpoolMapModel::max> tools;
    if (!atelier::mmu_enabled() || GCodeInfo::getInstance().is_od3d_stylo() || file_tools(tools) == 0) {
        hide();
    }
}

void MI_SPOOL_REMAP::click(IWindowMenu &) {
    open_screen<ScreenSpoolMap>();
}

ScreenSpoolMap::ScreenSpoolMap()
    : ui::PageScreen(true, ui::paint<SpoolMapModel, draw_spool_map>, &model, &model.chrome, style::page_area)
    , header(this, ui::tr(N_("Spools")), true)
    , tools {}
    , count(file_tools(tools))
    , zones(this, [this](uint8_t i) { return layout::inset(spool_map::row(count, i), style::ring); }) // les lignes se touchent : la cible est la ligne, sans anneau
    , tabs(this, section_tab()) {
    model.count = count;
    for (uint8_t i = count; i < SpoolMapModel::max; ++i) {
        zones[i].Hide();
    }
    update();
    if (count) {
        // La molette sur la première ligne qui ne va pas : un clic pour la corriger
        uint8_t first = 0;
        for (uint8_t i = count; i-- > 0;) {
            first = model.pairs[i].warn ? i : first;
        }
        zones[first].SetFocus();
    }
}

void ScreenSpoolMap::update() {
    if (const bool open = spool_remap::is_open(); open != model.open) {
        model.open = open;
        mark(style::page_area);
    }
    for (uint8_t i = 0; i < count; ++i) {
        if (const SpoolPair p = read_pair(tools[i]); !(p == model.pairs[i])) {
            model.pairs[i] = p;
            mark(spool_map::row(count, i));
        }
    }
}

void ScreenSpoolMap::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::CHILD_CLICK) {
        const uintptr_t i = reinterpret_cast<uintptr_t>(param);
        if (i < count) {
            remap_tool = tools[i];
            const uint8_t slot = spool_assign::current_order()[remap_tool];
            if (model.open) {
                remap_pair = model.pairs[i];
                open_slot_pick(_("Which spool?"), _("Choose a spool of the same material"), slot, remap_to, &remap_pair);
            } else {
                spool_remap::request(remap_tool, slot); // fenêtre fermée : Marlin refuse et dit pourquoi
            }
        }
        return;
    }
    if (event == GUI_event_t::LOOP) {
        update();
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

// ---- Paramètres › « Températures » ----

namespace {

    /// MMU-7 : « Fichier » (0) sur les deux lignes : l'impression aussi rend la main au fichier (hand_temps::set)
    NumericInputConfig spool_temp_config() {
        NumericInputConfig config = numeric_input_config::nozzle_temperature(PhysicalToolIndex::from_raw(0));
        config.min_value = hand_temps::min_celsius;
        config.special_value_str = N_("File");
        return config;
    }

    /// Une température d'une bobine ; « Fichier » : pas réglée à la main, ou laissée au trancheur
    class MI_SPOOL_TEMP final : private NumericInputConfigHolder, public WiSpin {
    public:
        MI_SPOOL_TEMP(uint8_t tool, hand_temps::Kind kind)
            : NumericInputConfigHolder { spool_temp_config() }
            , WiSpin(0, NumericInputConfigHolder::owned_config, string_view_utf8 {}, &img::nozzle_16x16)
            , tool(tool)
            , kind(kind) {
            const char *material = GCodeInfo::getInstance().get_extruder_info(GcodeToolIndex::from_raw(tool)).filament_name.data();
            SetLabel((kind == hand_temps::print ? _("Slot %d · %s\nPrinting") : _("Slot %d · %s\nRamming, before a change")).formatted(label_params, spool_assign::current_order()[tool] + 1, material)); // « Emplacement 2 · PLA » comme la fiche
            show();
        }

    protected:
        void OnClick() override {
            // MMU-7 : ouverte puis refermée sans tourner, rien (la valeur montrée hors première couche passait en consigne)
            if (const int16_t v = int16_t(value()); v != shown) {
                hand_temps::set(kind, tool, v);
            }
        }
        void Loop() override {
            WiSpin::Loop();
            if (!is_edited()) {
                show(); // réglée ailleurs, ou ramming vu dans le fichier
            }
        }

    private:
        void show() {
            const int16_t now = hand_temps::get(kind, tool);
            shown = now > 0 ? now : 0; // RG1-2 : « Fichier » sur les deux lignes quand rien n'est réglé à la main
            set_value(shown);
        }

        const uint8_t tool; ///< outil du fichier
        const hand_temps::Kind kind;
        int16_t shown = 0; ///< la valeur montrée hors édition (MMU-7)
        StringViewUtf8Parameters<20> label_params;
    };

    /// Le plateau, ou la buse pendant le palpage ; « Fichier » : comme le fichier le demande
    class MI_SHARED_TEMP final : private NumericInputConfigHolder, public WiSpin {
    public:
        explicit MI_SHARED_TEMP(hand_temps::Shared which)
            : NumericInputConfigHolder { config(which) }
            , WiSpin(0, NumericInputConfigHolder::owned_config, _(which == hand_temps::Shared::bed ? N_("Bed\nUntil the end of the print") : N_("Nozzle while probing\nUsually 170°C")),
                  which == hand_temps::Shared::bed ? &img::heatbed_16x16 : &img::nozzle_16x16)
            , which(which) {
            show();
        }

    protected:
        void OnClick() override {
            if (const int16_t v = int16_t(value()); v != shown) {
                hand_temps::set(which, v);
            }
        }
        void Loop() override {
            WiSpin::Loop();
            if (!is_edited()) {
                show(); // réglé ailleurs
            }
        }

    private:
        static NumericInputConfig config(hand_temps::Shared which) {
            NumericInputConfig c = numeric_input_config::bed_temperature;
            if (which == hand_temps::Shared::probe) {
                c.min_value = hand_temps::probe_min;
                c.max_value = hand_temps::probe_max;
            } else {
                c.min_value = 20; // un plateau froid ; éteint : l'aperçu des températures
            }
            c.special_value = 0;
            c.special_value_str = N_("File");
            return c;
        }
        void show() {
            shown = hand_temps::get(which);
            set_value(shown);
        }

        const hand_temps::Shared which;
        int16_t shown = 0; ///< la valeur montrée hors édition
    };

    constexpr uint8_t shared_rows = 1 + uint8_t(hand_temps::Shared::count); ///< MI_RETURN, plateau, palpage

    /// Lignes d'une bobine : impression, et ramming s'il y en a plusieurs
    constexpr uint8_t spool_rows(uint8_t spools) {
        return spools > 1 ? hand_temps::kind_count : 1;
    }

    constexpr screen_menu_virtual::Configuration spool_temps_menu {
        .item_count = [] {
            std::array<uint8_t, SpoolMapModel::max> tools;
            const uint8_t n = file_tools(tools);
            return shared_rows + n * spool_rows(n);
        },
        .item_constructor = [](WindowMenuVirtual::ItemVariant &variant, int index) {
            if (index == 0) {
                variant.emplace<MI_RETURN>();
                return;
            }
            if (index < shared_rows) {
                variant.emplace<MI_SHARED_TEMP>(hand_temps::Shared(index - 1));
                return;
            }
            std::array<uint8_t, SpoolMapModel::max> tools;
            const uint8_t rows = spool_rows(file_tools(tools));
            const int i = index - shared_rows;
            variant.emplace<MI_SPOOL_TEMP>(tools[i / rows], hand_temps::Kind(i % rows));
        },
        .title = N_("Temperatures"),
    };

} // namespace

MI_SPOOL_TEMPERATURES::MI_SPOOL_TEMPERATURES()
    : MenuLink(N_("Temperatures\nBed, probing, each spool"), &img::nozzle_16x16) {
    if (GCodeInfo::getInstance().is_od3d_stylo()) {
        hide();
    }
}

void MI_SPOOL_TEMPERATURES::click(IWindowMenu &) {
    Screens::Access()->Open(ScreenFactory::ScreenWithArg<ScreenMenuVirtual>(&spool_temps_menu));
}

// ---- Moteurs ----

namespace {

    // Registres du MMU (Prusa-Firmware-MMU, registers.cpp) : 0 à 4 = emplacement, 5 = parking / galet libre
    constexpr uint8_t reg_selector = 0x1b;
    constexpr uint8_t reg_idler = 0x1c;
    constexpr uint8_t park = 5;

    /// F12 : registre de la poulie, ajouté par notre firmware du MMU (Prusa-Firmware-MMU OneDrop3D, branche
    /// od3d/f12-poulie, logic/pulley_service.h). Valeur = emplacement * 256 + mm (octet signé) ; 0 = arrêt ;
    /// emplacement 0 à 4 = galet serré, poulie de ±mm puis galet relâché ; 5 = galet libre, rotation à |mm| mm/s
    /// arrêtée par le MMU lui-même après 60 s.
    constexpr uint8_t reg_pulley = 0x24;
    constexpr int8_t pulley_step_mm = 10;
    constexpr int8_t clean_speed_mm_s = 10; ///< rotation lente
    constexpr uint32_t clean_ms = 60'000; ///< durée maximale fixée par le firmware du MMU
    constexpr uint16_t pulley_request(uint8_t slot, int8_t mm) {
        return uint16_t(slot << 8 | uint8_t(mm));
    }

    /// Le MMU doit rapporter 3.0.4 (sinon l'imprimante le refuse) : notre firmware se reconnaît à son numéro de build,
    /// le nombre de commits de sa branche. Officiel Prusa 3.0.4 : 935 ; OneDrop3D F0 : 936 ; le registre 0x24 existe
    /// depuis le build 939 (commit F12 de od3d/f12-poulie).
    constexpr uint16_t mmu_build_with_pulley = 939;

    /// BUG-1 : un galet serré garde son moteur à 530 mA (Idler::FinishMove du firmware MMU). Chez Prusa, il n'est
    /// serré que le temps d'un chargement : ici, on le relâche seul après ce délai sans nouvelle commande.
    constexpr uint32_t idler_release_ms = 120'000;

    /// N1 : la note « imprimante occupée » attend ce délai, chaque clic d'ici occupant l'imprimante un instant (M708)
    constexpr uint32_t busy_note_ms = 1'000;

    /// Position rapportée par le MMU (registres lus à chaque interrogation) ; -1 si inconnue (MMU absent, prise
    /// d'origine en cours = 0xff)
    int8_t reported(uint8_t value) {
        return value <= park ? int8_t(value) : int8_t(-1);
    }

    // Les cases : 0 à 2 la poulie (-10 mm, +10 mm, nettoyer / arrêter), 3 à 8 le sélecteur (emplacements 1 à 5 puis
    // parking), 9 à 14 le galet (libre, puis serré sur 1 à 5). Panneau et case de chacune
    enum MotorCell : uint8_t {
        cell_back = 0,
        cell_forward,
        cell_clean,
        cell_selector, ///< + 0 à 5
        cell_idler = cell_selector + 6, ///< + 0 à 5
    };
    static_assert(cell_idler + 6 == ScreenMMUMotors::cells);
    constexpr uint8_t motor_panel(uint8_t k) {
        return k < cell_selector ? 0 : k < cell_idler ? 1
                                                      : 2;
    }
    constexpr uint8_t motor_index(uint8_t k) {
        return k < cell_selector ? k : k < cell_idler ? k - cell_selector
                                                      : k - cell_idler;
    }
    constexpr uint8_t motor_columns(uint8_t k) {
        return k < cell_selector ? 3 : 6;
    }
    constexpr Rect16 motor_body(uint8_t k) {
        return panels::cell(motor_panel(k), motor_columns(k), motor_index(k));
    }
    constexpr uint8_t motor_tag(uint8_t k) {
        return panels::tag(motor_panel(k), motor_index(k));
    }

    constexpr const char *slot_numbers[] = { "1", "2", "3", "4", "5" };

    /// Titre de la poulie : à quoi elle sert ; court (« Poulie ») quand la note, plus longue, dit pourquoi tout est gris
    constexpr const char *pulley_title = N_("Pulley (pushes the filament)");

    /// T188 (relecture B3) : un test du MMU tourne (frottement, vitesse de la poulie, tube PTFE) : la note le dit
    bool mmu_test_running() {
        return mmu_rub::is_running() || mmu_speed::is_running() || ptfe::status().result == ptfe::Result::running;
    }

} // namespace

ScreenMMUMotors::ScreenMMUMotors()
    : ui::PageScreen(true, ui::paint<PanelsModel, draw_panels>, &model, &model.chrome, style::page_area)
    , header(this, ui::tr(N_("MMU motors")), true)
    , zones(this, motor_body, motor_tag)
    , tabs(this, section_tab()) { // O1 : depuis Contrôle › Axes du MMU, l'onglet Accueil reste allumé
    model.panel[0] = { .title = ui::tr(pulley_title), .columns = 3, .cells = 3 };
    model.panel[0].cell[cell_back] = { .label = ui::tr(N_("Back 10 mm")), .first = 0 };
    model.panel[0].cell[cell_forward] = { .label = ui::tr(N_("Forward 10 mm")), .first = 1 };
    model.panel[0].cell[cell_clean] = { .label = ui::tr(N_("Clean")), .first = 2 };
    model.panel[1] = { .title = ui::tr(N_("Selector (picks the spool)")), .columns = 6, .cells = 6 };
    model.panel[2] = { .title = ui::tr(N_("Pressure roller (idler)")), .columns = 6, .cells = 6 };
    for (uint8_t i = 0; i < 6; ++i) {
        PanelsModel::Cell &sel = model.panel[1].cell[i];
        sel.first = i;
        if (i < park) {
            sel.label = ui::raw(slot_numbers[i]);
            sel.spool = Slot::read(i).look;
            sel.has_spool = true;
        } else {
            sel.label = ui::tr(N_("Park")); // 6 caractères au plus (bouton de 68 px)
        }
        // Case 0 = galet libre (valeur 5), cases 1 à 5 = serré sur l'emplacement 0 à 4
        PanelsModel::Cell &idl = model.panel[2].cell[i];
        idl.first = i;
        idl.label = i == 0 ? ui::tr(N_("Free")) : ui::raw(slot_numbers[i - 1]);
    }
    for (uint8_t p = 0; p < PanelsModel::count; ++p) {
        model.panel[p].note = ui::raw(notes[p].data());
    }
    // Poulie : rotation libre et pas de 10 mm demandent le registre 0x24 de notre firmware du MMU (F12) ; sans lui,
    // les boutons restent grisés avec la note « bientôt : firmware MMU » (update)
    for (const uint8_t k : { cell_back, cell_forward, cell_clean }) {
        enable(k, false);
    }
    update();
    show();
    if (model.panel[1].cell[0].enabled) {
        zones[cell_selector].SetFocus();
    } else {
        keep_focus(*this);
    }
}

ScreenMMUMotors::~ScreenMMUMotors() {
    // Sans dialogue (destruction de l'écran) : mise en file sans attendre (UI-35 : file pleine, pas d'écran rouge ; le MMU
    // arrête seul le nettoyage au bout de 60 s)
    if (cleaning && atelier::mmu_active()) {
        (void)marlin_client::gcode_try("M708 A0x24 X0");
    }
    // B3 : aussi quand le serrage demandé n'a pas encore été vu (il attend peut-être dans la file) : le relâchement le
    // suit ; relâcher un galet libre ne fait rien
    if (engaged_here && atelier::mmu_active()) {
        (void)marlin_client::gcode_try("M708 A0x1c X5");
    }
}

int8_t ScreenMMUMotors::pulley_slot() const {
    if (idler_at >= 0 && idler_at < park) {
        return idler_at;
    }
    return selector_at >= 0 && selector_at < park ? selector_at : int8_t(-1);
}

void ScreenMMUMotors::enable(uint8_t k, bool on, bool busy) {
    // N1 : occupée, la case est grisée mais garde sa cible (notre propre M708 occupe l'imprimante un instant : le focus
    // ne part pas sur les onglets, comme « Pause », UI-53) ; son clic ne fait rien
    if (bool &drawn = model.panel[motor_panel(k)].cell[motor_index(k)].enabled; drawn != (on && !busy)) {
        drawn = on && !busy;
        mark(style::with_ring(motor_body(k)));
    }
    const bool pulley = k == cell_back || k == cell_forward || k == cell_clean;
    const bool selector = k >= cell_selector && k < cell_selector + 6;
    zones[k].enable(on, !atelier::can_run()                          ? ui::why::printing // repeinte si elle change ; inactive, elle passe le focus
            : !atelier::mmu_active()                                 ? mmu_why()
            : pulley && !pulley_supported                            ? ui::why::mmu_firmware
            : cleaning                                               ? ui::why::cleaning
            : (pulley || selector) && marlin_vars().mmu2_finda.get() ? ui::why::in_selector
                                                                     : ui::why::other);
}

void ScreenMMUMotors::restyle(uint8_t k, ui::Look look, ui::Text label) {
    PanelsModel::Cell &cell = model.panel[motor_panel(k)].cell[motor_index(k)];
    if (cell.look != look || !(cell.label == label)) {
        cell.look = look;
        cell.label = label;
        mark(style::with_ring(motor_body(k)));
    }
}

void ScreenMMUMotors::set_note(uint8_t p, const string_view_utf8 &text) {
    std::array<char, 48> now {};
    text.copyToRAM(now);
    if (now != notes[p]) {
        notes[p] = now;
        mark(ui::panel_head(panels::panel(p)));
    }
}

void ScreenMMUMotors::update() {
    const bool active = atelier::mmu_active();
    const bool testing = active && mmu_test_running();
    // N1 : un G-code tourne ou attend (test du MMU, M70x, M1704, M109, file pleine), comme screen_menu_move.cpp. Une
    // commande des moteurs passerait après lui : le galet serré là par une autre opération passerait pour le nôtre, puis
    // notre serrage arriverait après son rangement, et plus rien ne le relâcherait
    const bool busy = testing || marlin_vars().is_processing.get();
    const bool ok = active && atelier::can_run();
    if (!busy || testing) {
        free_ms = ticks_ms();
    }
    const bool waiting = ticks_ms() - free_ms >= busy_note_ms;

    // Vraies positions (et non la dernière demande) : on voit un galet resté serré
    const int8_t sel = active ? reported(MMU2::mmu2.SelectorSlot()) : int8_t(-1);
    const int8_t idl = active ? reported(MMU2::mmu2.IdlerSlot()) : int8_t(-1);
    // B3 : relâché seulement après avoir été vu serré là où on l'a demandé (avant, 5 s au repos suffisaient : un serrage
    // en attente dans la file passait pour fait, et personne ne le relâchait ensuite)
    if (engaged_here && idl == engaged_slot) {
        engaged_seen = true;
    }
    if (engaged_here && engaged_seen && idl == park) {
        engaged_here = false; // relâché (par nous, par Prusa ou par le MMU)
    }
    int16_t left = -1;
    if (engaged_here) {
        const int32_t remaining = int32_t(idler_release_ms) - int32_t(ticks_ms() - engaged_ms);
        if (remaining <= 0) {
            if (marlin_client::gcode_try("M708 A0x1c X5") == marlin_client::GcodeTryResult::Submitted) {
                engaged_here = false;
            }
        } else {
            left = int16_t((remaining + 999) / 1000);
        }
    }
    // F12 : le MMU arrête seul le nettoyage après 60 s
    const bool supported = active && MMU2::mmu2.GetMMUFWVersionBuild() >= mmu_build_with_pulley;
    int16_t clean = -1;
    if (cleaning) {
        const int32_t remaining = int32_t(clean_ms) - int32_t(ticks_ms() - cleaning_ms);
        if (remaining <= 0 || !active) {
            cleaning = false;
        } else {
            clean = int16_t((remaining + 999) / 1000);
        }
    }
    // Le MMU refuse de bouger le sélecteur quand le FINDA voit un filament (selector.cpp) : bouton inactif.
    // Il refuse aussi la poulie (registre 0x24) dès qu'un filament est dans le sélecteur.
    const bool finda = marlin_vars().mmu2_finda.get();
    // Pourquoi tout ou presque est gris, et quoi faire (B3, N1, BOB-5)
    const char *const reason = testing ? N_("MMU test running")
        : !atelier::can_run()         ? N_("Not while printing")
        : waiting                     ? N_("Printer busy, wait a moment")
        : !atelier::mmu_enabled()     ? N_("MMU off: turn it on in MMU settings")
        : !active                     ? N_("MMU not ready: wait, or restart it")
        : !supported                  ? N_("MMU firmware to update")
        : finda && clean < 0          ? N_("Filament inside: unload it first")
                                      : static_cast<const char *>(nullptr);
    if (sel != selector_at || idl != idler_at || left != seconds_left || supported != pulley_supported || clean != clean_left || reason != blocked) {
        selector_at = sel;
        idler_at = idl;
        seconds_left = left;
        pulley_supported = supported;
        clean_left = clean;
        blocked = reason;
        show();
    }

    const bool selector_ok = ok && !finda && !cleaning;
    for (uint8_t i = 0; i < 6; ++i) {
        enable(cell_selector + i, selector_ok, busy);
        // Pendant le nettoyage, le galet ne doit pas serrer un filament contre la poulie qui tourne
        enable(cell_idler + i, ok && !cleaning, busy);
    }
    const bool pulley_ok = ok && supported && !finda;
    enable(cell_back, pulley_ok && !cleaning && pulley_slot() >= 0, busy);
    enable(cell_forward, pulley_ok && !cleaning && pulley_slot() >= 0, busy);
    enable(cell_clean, pulley_ok || cleaning, busy && !cleaning); // « Arrêter le nettoyage » jamais grisé
    keep_focus(*this);
}

void ScreenMMUMotors::show() {
    for (uint8_t i = 0; i < 6; ++i) {
        PanelsModel::Cell &sel = model.panel[1].cell[i];
        restyle(cell_selector + i, i == selector_at ? ui::Look::selected : ui::Look::raised, sel.label);
        // Case 0 = galet libre (valeur 5), cases 1 à 5 = serré sur l'emplacement 0 à 4
        const int idler_value = i == 0 ? park : i - 1;
        restyle(cell_idler + i, idler_value == idler_at ? ui::Look::selected : ui::Look::raised, model.panel[2].cell[i].label);
    }
    const int8_t slot = pulley_slot();
    StringViewUtf8Parameters<8> params;
    const bool usual = !blocked && clean_left < 0; // la note d'un pas de 10 mm est courte : le titre dit à quoi sert la poulie
    model.panel[0].title = ui::tr(usual ? pulley_title : N_("Pulley"));
    mark(ui::panel_head(panels::panel(0)));
    if (blocked) {
        set_note(0, _(blocked));
    } else if (clean_left >= 0) {
        set_note(0, _("Turns: brush it (stops in %d s)").formatted(params, clean_left));
    } else if (slot < 0) {
        set_note(0, _("Choose a slot"));
    } else {
        set_note(0, _("On slot %d").formatted(params, slot + 1));
    }
    // E4 : « Nettoyer » en bouton ordinaire au repos, « Arrêter le nettoyage » en danger
    restyle(cell_clean, clean_left >= 0 ? ui::Look::danger : ui::Look::raised, clean_left >= 0 ? ui::tr(N_("Stop cleaning")) : ui::tr(N_("Clean")));

    if (selector_at < 0) {
        set_note(1, string_view_utf8::MakeNULLSTR());
    } else if (selector_at == park) {
        set_note(1, _("Parked"));
    } else {
        set_note(1, _("Position: %d").formatted(params, selector_at + 1));
    }
    if (idler_at < 0) {
        set_note(2, string_view_utf8::MakeNULLSTR());
    } else if (idler_at == park) {
        set_note(2, _("Not pressed"));
    } else if (seconds_left >= 0) {
        set_note(2, _("On %d, free in %d s").formatted(params, idler_at + 1, seconds_left));
    } else {
        set_note(2, _("Pressed on %d").formatted(params, idler_at + 1));
    }
}

void ScreenMMUMotors::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::CHILD_CLICK: {
        const uint8_t tag = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        const uint8_t p = tag / PanelsModel::max_cells, i = tag % PanelsModel::max_cells;
        if (p >= PanelsModel::count || !model.panel[p].cell[i].enabled) {
            show_notice(_(ui::why::busy), true); // N1 : grisée (imprimante occupée), elle garde sa cible mais ne fait rien
            return;
        }
        if (p == 0 && (i == cell_back || i == cell_forward)) {
            // Pas de 10 mm : le MMU serre le galet, tourne, puis le relâche lui-même
            if (const int8_t slot = pulley_slot(); slot >= 0) {
                atelier::write_register(reg_pulley, pulley_request(slot, int8_t(i == cell_back ? -pulley_step_mm : pulley_step_mm)));
            }
        } else if (p == 0 && i == cell_clean) {
            if (cleaning) {
                if (atelier::write_register(reg_pulley, 0)) {
                    cleaning = false;
                }
            } else if (atelier::write_register(reg_pulley, pulley_request(park, clean_speed_mm_s))) {
                // Le galet est libéré par le MMU : plus rien à relâcher ici
                engaged_here = false;
                cleaning = true;
                cleaning_ms = ticks_ms();
            }
            update();
        } else if (p == 1 && i <= park) {
            atelier::write_register(reg_selector, i); // 0 à 4, 5 = parking ; la position affichée suit le MMU (update)
        } else if (p == 2 && i <= park) {
            const uint8_t value = i == 0 ? park : i - 1;
            if (atelier::write_register(reg_idler, value) && value != park) {
                engaged_here = true;
                engaged_slot = int8_t(value);
                engaged_seen = false;
                engaged_ms = ticks_ms();
            }
        }
        return;
    }

    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

// ---- Menus Prusa ----

ScreenMenuMMUSettings::ScreenMenuMMUSettings()
    : ScreenMenuMMUSettingsBase(_("MMU settings"), &img::settings_16x16) {
    Item<MI_MMU_ENABLE>().SetIconId(&img::finda_16x16);
    Item<MI_MMU_CUTTER>().SetIconId(&img::cutter_16x16);
#if HAS_TOOL_MAPPING()
    Item<MI_TOOL_MAPPING_PRESET>().SetIconId(&img::spool_16x16);
#endif
    Item<MI_MMU_STEALTH_MODE>().SetIconId(&img::speaker_16x16);
    Item<MI_MMU_FRONT_PTFE_LENGTH>().SetIconId(&img::width_16x16);
    lock();
}

void ScreenMenuMMUSettings::lock() {
    lock_while_printing(Item<MI_MMU_ENABLE>());
    lock_while_printing(Item<MI_MMU_FRONT_PTFE_LENGTH>()); // revue de UI-32 : elle sert au prochain changement d'outil
    // RG1-4 : l'écriture du firmware du MMU refuse le coupage (M709) : la ligne se grise au lieu de revenir en place sans rien dire
    if (const auto phase = mmu_flash::status().phase; phase == mmu_flash::Phase::connecting || phase == mmu_flash::Phase::writing) {
        Item<MI_MMU_ENABLE>().set_enabled(false);
    }
}

void ScreenMenuMMUSettings::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP) {
        lock();
    }
    ScreenMenuMMUSettingsBase::windowEvent(sender, event, param);
}

ScreenMenuMMUInfo::ScreenMenuMMUInfo()
    : ScreenMenuMMUInfoBase(_("MMU info"), &img::info_16x16) {
    Item<MI_INFO_FINDA>().SetIconId(&img::finda_16x16);
    Item<MI_MMU_LOAD_FAILS>().SetIconId(&img::warning_16x16);
    Item<MI_MMU_TOTAL_LOAD_FAILS>().SetIconId(&img::warning_16x16);
    Item<MI_MMU_GENERAL_FAILS>().SetIconId(&img::warning_16x16);
    Item<MI_MMU_TOTAL_GENERAL_FAILS>().SetIconId(&img::warning_16x16);
}

// ---- Contrôle › Axes du MMU ----

MI_MMU_AXES::MI_MMU_AXES()
    : MenuLink(N_("MMU motors"), &img::spool_16x16) {} // MMU-19 : le titre de son écran

void MI_MMU_AXES::click(IWindowMenu &) {
    open_screen<ScreenMMUMotors>();
}
#endif

} // namespace od3d
