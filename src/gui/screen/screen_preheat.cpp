#include "screen_preheat.hpp"

#include "img_resources.hpp"
#include "marlin_client.hpp"
#include "stdlib.h"
#include "i18n.h"
#include <filament_gui.hpp>
#include <utils/string_builder.hpp>
#include <utils/variant_utils.hpp>
#include <gui/screen/filament/screen_filament_detail.hpp>
#include <ScreenHandler.hpp>
#include <gui/standard_frame/frame_prompt.hpp>
#include <tool/physical_tool.hpp>
#include <bsod/bsod.h>
#include <client_response_texts.hpp>
#include <feature/compatibility_checks/filament_compatibility.hpp>
#include <gui/standard_frame/frame_wait.hpp>
#include <filament_to_load.hpp>
#include <option/has_mmu2.h>
#if HAS_MMU2()
    #include <feature/od3d/filament_memory_od3d.hpp>
#endif

#if HAS_ANFC()
    #include <feature/openprinttag/tool_tag.hpp>
    #include <screen/openprinttag/screen_opt_filament_detail.hpp>
    #include <gui/standard_frame/frame_opt_prompt.hpp>
    #include <feature/openprinttag/requests_read_multi.hpp>
#endif

namespace {

[[nodiscard]] bool should_ask_for_filament_color(PreheatMode mode) {
    switch (mode) {
    case PreheatMode::preheat:
    case PreheatMode::unload:
    case PreheatMode::purge:
        return false;

    case PreheatMode::standard_load:
    case PreheatMode::change_load:
    case PreheatMode::autoload:
        return config_store().should_load_ask_for_filament_color();
    }

    bsod_unreachable();
}

using PreheatToolIndex = PreheatData::ToolIndex;

class WindowMenuPreheat;

/// OneDrop3D : « PLA », puis « Buse 215° · plateau 60° », comme Réglages › Filaments (chez Prusa : « 215/60 » à droite)
class MI_FILAMENT : public IWindowMenuItem {
public:
    MI_FILAMENT(FilamentType filament_type, PreheatToolIndex target_extruder, PreheatMode mode);
    void click(IWindowMenu &) final;

    const FilamentType filament_type;
    const PreheatToolIndex tool;
    const PreheatMode mode;
    std::array<char, 64> text;
};

#if HAS_ANFC()
class MI_FROM_OPENPRINTTAG : public IWindowMenuItem {
public:
    MI_FROM_OPENPRINTTAG(VirtualToolIndex tool, PreheatMode mode);

    void click(IWindowMenu &) final;
    void Loop() final;

    const VirtualToolIndex tool_;
    const PreheatMode mode_;
};

#endif

class WindowMenuPreheat : public WindowMenuVirtual {

public:
    WindowMenuPreheat(window_t *parent, const Rect16 &rect);

    void set_data(const PreheatData &data);
    void set_show_all_filaments(bool set);

    int item_count() const final {
        return index_mapping.total_item_count();
    }

protected:
    void update_list();
    void setup_item(ItemVariant &variant, int index) final;

protected:
    void screenEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    enum class Item {
        return_,
#if HAS_ANFC()
        from_openprinttag,
#endif
        filament_section,
        show_all,
        cooldown,
        adhoc_filament,
    };

    static constexpr auto items = std::to_array<DynamicIndexMappingRecord<Item>>({
        { Item::return_, DynamicIndexMappingType::optional_item },
            { Item::cooldown, DynamicIndexMappingType::optional_item }, // OneDrop3D (25/12) : en haut, il fallait faire défiler toute la liste
#if HAS_ANFC()
            { Item::from_openprinttag, DynamicIndexMappingType::optional_item },
#endif
            { Item::filament_section, DynamicIndexMappingType::dynamic_section },
            { Item::adhoc_filament },
            { Item::show_all, DynamicIndexMappingType::optional_item },
    });

private:
    FilamentList filament_list;
    DynamicIndexMapping<items> index_mapping;
    bool show_all_filaments_ = false;

    /// Extruder we're doing the load/preheat for
    PreheatToolIndex tool = AllTools {};
    PreheatMode mode = PreheatMode::preheat;
};

// * MI_FILAMENT
MI_FILAMENT::MI_FILAMENT(FilamentType filament_type, PreheatToolIndex tool, PreheatMode mode)
    : IWindowMenuItem({}, nullptr, is_enabled_t::yes, is_hidden_t::no)
    , filament_type(filament_type)
    , tool(tool)
    , mode(mode) //
{
    const auto filament_params = filament_type.parameters();

    buddy::filament_compatibility::CompatibilityReport compat_report;
    const buddy::filament_compatibility::CompatibilityReportGenerateArgs compat_args {
        .filament = filament_params,
        .tools = stdext::to_variant(tool),
        .assume_filament_already_inserted = preheat_mode_assume_filament_already_inserted(mode),
    };
    compat_report.generate_noclear(compat_args);
    FilamentTypeGUI::setup_menu_item(filament_type, filament_params.name, *this, compat_report.compatibility_level());

    char heat[40];
    StringViewUtf8Parameters<12> params;
    _("Nozzle %d° · bed %d°").formatted(params, int(filament_params.nozzle_temperature), int(filament_params.heatbed_temperature)).copyToRAM(heat);
    snprintf(text.data(), text.size(), "%s\n%s", filament_params.name.data(), heat);
    SetLabel(string_view_utf8::MakeRAM(text.data()));
    if (!std::holds_alternative<UserFilamentType>(filament_type)) { // les vôtres gardent leur icône
        SetIconId(&img::spool_16x16);
    }
}

void MI_FILAMENT::click(IWindowMenu &) {
    ScreenPreheat::handle_filament_selection(filament_type, tool, mode);
}

#if HAS_ANFC()
// * MI_FROM_OPENPRINTTAG
MI_FROM_OPENPRINTTAG::MI_FROM_OPENPRINTTAG(VirtualToolIndex tool, PreheatMode mode)
    : IWindowMenuItem(_("Data From OpenPrintTag"), &img::openprinttag_white_16x16)
    , tool_(tool)
    , mode_(mode) {
}

void MI_FROM_OPENPRINTTAG::click(IWindowMenu &) {
    const auto tag = buddy::openprinttag::ToolTag::for_tool_ephemeral(tool_);
    if (!tag.has_value()) {
        // Will get disabled in Loop
        return;
    }

    Screens::Access()->Open(buddy::openprinttag::screen_openprinttag_preheat_mode_creator(*tag, mode_));
}

void MI_FROM_OPENPRINTTAG::Loop() {
    set_enabled(buddy::openprinttag::ToolTag::for_tool_ephemeral(tool_).has_value());
}
#endif

// * WindowMenuPreheat
WindowMenuPreheat::WindowMenuPreheat(window_t *parent, const Rect16 &rect)
    : WindowMenuVirtual(parent, rect, CloseScreenReturnBehavior::no) //
{
}

void WindowMenuPreheat::set_data(const PreheatData &data) {
    tool = data.tool;
    mode = data.mode;

    index_mapping.set_item_enabled<Item::return_>(data.has_return_option);
    index_mapping.set_item_enabled<Item::cooldown>(data.has_cooldown_option);

#if HAS_ANFC()
    index_mapping.set_item_enabled<Item::from_openprinttag>(
        std::holds_alternative<VirtualToolIndex>(tool) //
        && buddy::openprinttag::is_openprinttag_enabled(std::get<VirtualToolIndex>(tool)) //
        && buddy::openprinttag::is_openprinttag_reader_ready());
#endif

    update_list();
}

void WindowMenuPreheat::set_show_all_filaments(bool set) {
    if (show_all_filaments_ == set) {
        return;
    }

    const auto prev_focused_index = focused_item_index();
    show_all_filaments_ = set;
    update_list();
    move_focus_to_index(prev_focused_index);
}

void WindowMenuPreheat::update_list() {
    // In default view, filter out filaments incompatible with the installed hotend.
    // In "Show All" view, keep them but they'll be visually marked as incompatible.
    GenerateFilamentListConfig config {
        .visible_only = !show_all_filaments_,
        .visible_first = true,
        // compatible_with_tool defaults to NoTool (no filter) — used for the "Show All" view.
    };
    if (!show_all_filaments_) {
        config.compatible_with_tool = stdext::to_variant(tool);
    }
    generate_filament_list(filament_list, config);

    index_mapping.set_section_size<Item::filament_section>(filament_list.size());
    index_mapping.set_item_enabled<Item::show_all>(!show_all_filaments_);
    setup_items();

    // OneDrop3D : la matière de cette bobine déjà sous la molette, et à l'écran ; « Préchauffer » (tous les outils) : celle qui
    // est dans la buse
    std::optional<VirtualToolIndex> spool = stdext::get_optional<VirtualToolIndex>(tool);
    if (!spool && mode == PreheatMode::preheat) {
#if HAS_MMU2()
        spool = od3d::filament_memory::loaded_slot().transform(&VirtualToolIndex::from_raw);
#else
        spool = VirtualToolIndex::currently_selected_opt();
#endif
    }
    if (spool && !show_all_filaments_) {
        const auto it = std::ranges::find(filament_list, FilamentType::for_tool(*spool));
        if (it != filament_list.end()) {
            move_focus_to_index(index_mapping.to_index<Item::filament_section>(it - filament_list.begin()));
        }
    }

#if HAS_ANFC()
    // If an NFC tag is detected for the tool, auto-focus the "Data From OpenPrintTag" item.
    // Gate on the item's visibility, not the reader: a tag cached from before the reader dropped out must not focus a hidden item.
    // The item is enabled only for a VirtualToolIndex (set_data).
    if (index_mapping.is_item_enabled<Item::from_openprinttag>() //
        && buddy::openprinttag::ToolTag::for_tool_ephemeral(std::get<VirtualToolIndex>(tool)).has_value()) {
        move_focus_to_index(index_mapping.to_index<Item::from_openprinttag>());
    }
#endif
}

void WindowMenuPreheat::setup_item(ItemVariant &variant, int index) {
    const auto mapping = index_mapping.from_index(index);
    switch (mapping.item) {

    case Item::return_: {
        const auto callback = [this] {
            Validate(); /// don't redraw since we leave the menu
            marlin_client::FSM_response(PhasesPreheat::user_temp_selection, Response::Abort);
        };
        variant.emplace<WindowMenuCallbackItem>(_("Return"), callback, &img::folder_up_16x16);
        break;
    }

#if HAS_ANFC()
    case Item::from_openprinttag:
        variant.emplace<MI_FROM_OPENPRINTTAG>(std::get<VirtualToolIndex>(tool), mode);
        break;
#endif

    case Item::cooldown: {
        const auto callback = [] {
            marlin_client::FSM_response(PhasesPreheat::user_temp_selection, Response::Cooldown);
        };
        variant.emplace<WindowMenuCallbackItem>(_("Cool down"), callback, &img::temperature_16x16); // OneDrop3D : tuile G, le mot de l'écran Températures
        break;
    }

    case Item::show_all: {
        const auto callback = [this] {
            set_show_all_filaments(true);
        };
        variant.emplace<WindowMenuCallbackItem>(_("Show All\nHidden materials too"), callback);
        break;
    }

    case Item::filament_section:
        variant.emplace<MI_FILAMENT>(filament_list[mapping.pos_in_section], tool, mode);
        break;

    case Item::adhoc_filament: {
        const auto callback = [this] {
#if HAS_ANFC()
            FilamentType { PendingAdHocFilamentType {} }.modify_parameters([](FilamentTypeParameters &p) {
                // Clear OPT link that might have been left over in the data
                p.openprinttag_uid_hash = buddy::openprinttag::ToolTag::no_tag_hash;
                p.package_uuid = std::nullopt;
                p.material_uuid = std::nullopt;
                p.instance_uuid = std::nullopt;
            });
#endif

            const ScreenFilamentDetail::PreheatModeParams params {
                .tool = tool,
                .mode = mode,
            };
            Screens::Access()->Open(ScreenFactory::ScreenWithArg<ScreenFilamentDetail>(params));
        };
        variant.emplace<WindowMenuCallbackItem>(_("Custom\nYou choose the temperatures"), callback);
        break;
    }
    }
}

void WindowMenuPreheat::screenEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {

    case GUI_event_t::TOUCH_SWIPE_LEFT:
    case GUI_event_t::TOUCH_SWIPE_RIGHT:
        if (index_mapping.is_item_enabled<Item::return_>()) {
            marlin_client::FSM_response(PhasesPreheat::user_temp_selection, Response::Abort);
            return;
        }
        break;

    default:
        break;
    }

    WindowMenuVirtual::screenEvent(sender, event, param);
}

// * Frames
using Phase = PhasesPreheat;

/// OneDrop3D (interface G) : pas d'onglets ici, 6 lignes entières puis le haut de la 7e jusqu'au bas de l'écran
constexpr Rect16 preheat_list_rect = Rect16::fromLTRB(od3d::list_rect.Left(), od3d::list_rect.Top(), od3d::list_rect.Right() + 1, GuiDefaults::ScreenHeight);

struct FrameFilamentSelection {
    od3d::MenuList<WindowMenuPreheat> menu; ///< OneDrop3D (interface G) : liste G, 6 lignes et demie sous l'en-tête G

    FrameFilamentSelection(window_frame_t *parent)
        : menu(parent, preheat_list_rect) {
        parent->CaptureNormalWindow(menu);
    }

    void update(const fsm::PhaseData &data) {
        menu.menu.set_data(PreheatData::deserialize(data));
    }
};
static_assert(common_frames::is_update_callable<FrameFilamentSelection>);

#if HAS_ANFC()
// Note: we need the window_t so that we can hook to the loop event
class FrameAskLoadOpenPrintTag : public buddy::openprinttag::FrameOPTPrompt {

    static constexpr auto phase = PhasesPreheat::ask_load_openprinttag;
    static constexpr auto &responses = ClientResponses::preheat_responses[phase];

public:
    FrameAskLoadOpenPrintTag(window_frame_t *parent)
        : FrameOPTPrompt(parent, _("Load from OpenPrintTag?")) {

        radio().set_fsm_and_phase(phase);
    }

    void update(const fsm::PhaseData &data) {
        const auto d = PreheatData::deserialize(data);

        const auto tool = stdext::get_optional<VirtualToolIndex>(d.tool);
        if (!tool) {
            on_error();
            return;
        }

        const auto tag = buddy::openprinttag::ToolTag::for_tool_ephemeral(*tool);
        setup_tag(tag, [this] { on_error(); });
    }

    void on_error() {
        static constexpr Response error_response = Response::No;
        static_assert(std::ranges::contains(responses, error_response));
        marlin_client::FSM_response(phase, error_response);
    }
};
static_assert(common_frames::is_update_callable<FrameAskLoadOpenPrintTag>);

struct FrameOPTParameters {
    FrameOPTParameters(window_frame_t *) {}

    void update(const fsm::PhaseData &data) {
        const auto d = PreheatData::deserialize(data);

        if (const auto tag = buddy::openprinttag::ToolTag::for_tool_ephemeral(std::get<VirtualToolIndex>(d.tool))) {
            Screens::Access()->Open(screen_openprinttag_preheat_mode_creator(*tag, d.mode));
        }

        // Switch to a different phase to prevent the screen reopening again after it closes
        // See hack explanation in PhasesPreheat::openprinttag_parameters doxygen
        marlin_client::FSM_response(PhasesPreheat::openprinttag_parameters, Response::Ok);
    }
};
static_assert(common_frames::is_update_callable<FrameOPTParameters>);

#endif

using Frames
    = FrameDefinitionList<ScreenPreheat::FrameStorage,
#if HAS_ANFC()
        FrameDefinition<Phase::loading_openprinttag, FrameWait, N_("Loading OpenPrintTag...")>,
        FrameDefinition<Phase::ask_load_openprinttag, FrameAskLoadOpenPrintTag>,
        FrameDefinition<Phase::openprinttag_parameters, FrameOPTParameters>,
#endif
        FrameDefinition<Phase::user_temp_selection, FrameFilamentSelection>>;

} // namespace

// * ScreenPreheat
namespace {
// OneDrop3D (interface G) : en-tête G de 40 px, puis la liste et sa ligne « Retour » (pas d'onglets : la machine à états attend une réponse)
constexpr Rect16 preheat_inner_rect = Rect16::fromLTRB(0, od3d::style::header_line.Top() + 1, GuiDefaults::ScreenWidth, GuiDefaults::ScreenHeight);
static_assert(od3d::style::inside(preheat_inner_rect, preheat_list_rect));

void abort_preheat() {
    marlin_client::FSM_response(PhasesPreheat::user_temp_selection, Response::Abort);
}
} // namespace

ScreenPreheat::ScreenPreheat()
    : ScreenFSM(nullptr, preheat_inner_rect, true) {
    od3d::chrome::gap_screen(this);
    create_frame();
}

void ScreenPreheat::unconditionalDraw() {
    od3d::fill_background(*this, getFirstNormal(), getLastNormal());
}

ScreenPreheat::~ScreenPreheat() {
    destroy_frame();
}

bool ScreenPreheat::handle_filament_selection(FilamentType filament_type, PreheatData::ToolIndex tool, PreheatMode mode) {
    const buddy::filament_compatibility::CompatibilityReportGenerateArgs compat_args {
        .filament = filament_type.parameters(),
        .tools = stdext::to_variant(tool),
        .assume_filament_already_inserted = preheat_mode_assume_filament_already_inserted(mode)
    };
    buddy::filament_compatibility::CompatibilityReport compat;
    compat.generate_noclear(compat_args);
    if (!compat.gui_confirm_all_incompatibilities(Response::Cancel)) {
        return false;
    }

    if (should_ask_for_filament_color(mode)
        // Don't ask for adhoc filaments - for those it should already be prefilled
        && !filament_type.is_adhoc()
        // Impossible to adhocise mutliple tools at once
        && std::holds_alternative<VirtualToolIndex>(tool)
        //
    ) {
        const auto virtual_tool = std::get<VirtualToolIndex>(tool);

        const auto color_opt = MenuItemColor::color_prompt_dialog(_("FILAMENT COLOR"), OptionalColor { std::nullopt });
        if (!color_opt.has_value()) {
            // User cancelled the color selection
            return false;
        }

        filament_type = filament::apply_load_color(filament_type, virtual_tool, *color_opt);
    }

    marlin_client::FSM_response_variant(PhasesPreheat::user_temp_selection, FSMResponseVariant::make<FilamentType>(filament_type));
    return true;
}

void ScreenPreheat::screenEvent(window_t *sender, GUI_event_t event, void *param) {
    // OneDrop3D (interface G) : appui long = la ligne « Retour », comme dans les menus G (le balayage passe par la liste)
    if (event == GUI_event_t::HELD_RELEASED && can_return && !GetFirstDialog()) {
        abort_preheat();
        return;
    }
    ScreenFSM::screenEvent(sender, event, param);
}

void ScreenPreheat::create_frame() {
    // OneDrop3D (interface G) : la liste G se peint d'une passe ; les cadres de Prusa (OpenPrintTag) gardent leur fond
    inner_frame.gaps_only = get_phase() == PhasesPreheat::user_temp_selection;
    Frames::create_frame(frame_storage, get_phase(), &inner_frame);
}

void ScreenPreheat::destroy_frame() {
    Frames::destroy_frame(frame_storage, get_phase());
}

void ScreenPreheat::update_frame() {
    const PreheatData data = PreheatData::deserialize(fsm_base_data.GetData());

    Frames::update_frame(frame_storage, get_phase(), fsm_base_data.GetData());

    const auto title = [&] -> const char * {
        switch (data.mode) {
        case PreheatMode::preheat:
            return N_("Preheating");

        case PreheatMode::standard_load:
        case PreheatMode::change_load:
        case PreheatMode::autoload:
            return N_("Material to load");

        case PreheatMode::unload:
            return N_("Material to unload");

        case PreheatMode::purge:
            return N_("Material to purge");
        }
        bsod_unreachable();
    }();

    header.SetText(_(title));

    // OneDrop3D (interface G) : l'appui long fait la ligne « Retour » de la liste
    can_return = get_phase() == PhasesPreheat::user_temp_selection && data.has_return_option;
}
