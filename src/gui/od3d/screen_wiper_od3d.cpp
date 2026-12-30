/// @file
#include "screen_wiper_od3d.hpp"

#include "accelerometer_guide_od3d.hpp" // may_start_measure
#include "atelier_od3d.hpp" // try_gcode
#include "confirm_od3d.hpp"
#include "menu_od3d.hpp" // enable_or_say
#include "screen_move_od3d.hpp"
#include "screen_wiper_guide_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <cmath>
#include <config_store/store_instance.hpp>
#include <cstdio>
#include <feature/od3d/wiper_od3d.hpp>
#include <feature/od3d/wiper_presets_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <printers.h>
#include <ScreenHandler.hpp>
#include <window_msgbox.hpp>

namespace od3d {

namespace {

    using wiper::Action;
    using wiper::Saved;

    constexpr auto kinds = std::to_array<const char *>({ N_("None"), N_("Prusa brush"), N_("Silicone pad"), N_("Other brush") });
    static_assert(kinds.size() == size_t(wiper::Kind::count));

#if PRINTER_IS_PRUSA_COREONEL()
    constexpr std::span<const wiper::Preset> known_presets { wiper::core_one_l_known }, more_presets {};
#else
    constexpr std::span<const wiper::Preset> known_presets { wiper::core_one_known }, more_presets { wiper::core_one_more };
#endif

    // Liste principale (30/12) : aucun, brosse de Prusa, les essuyeurs les plus connus, puis une sorte à placer soi-même
    constexpr int preset_first = 2, preset_count = int(known_presets.size());
    constexpr int kind_count = int(kinds.size()) + preset_count;

    int preset_index(std::span<const wiper::Preset> presets) {
        const Saved s = wiper::settings();
        for (size_t i = 0; i < presets.size(); ++i) {
            if (wiper::matches(s, presets[i])) {
                return int(i);
            }
        }
        return -1;
    }

    int kind_index() {
        if (const int i = preset_index(known_presets); i >= 0) {
            return preset_first + i;
        }
        const int kind = int(wiper::settings().kind);
        return kind < preset_first ? kind : kind + preset_count;
    }

    /// Un nom d'auteur ne se traduit pas
    string_view_utf8 preset_name(const wiper::Preset &p) {
        return string_view_utf8::MakeCPUFLASH(p.name);
    }

    /// La brosse de Prusa quittée : le même réglage que « Matériel »
    void leave_prusa_brush();

    /// Sa place est connue, sa hauteur non : l'assistant ne demande que ce qui manque
    void choose(const wiper::Preset &p) {
        leave_prusa_brush();
        wiper::set_settings(wiper::with_preset(wiper::settings(), p));
        if (p.mount == wiper::Mount::bed) {
            open_screen<ScreenWiperGuide>(); // au retour, cette liste est refaite
        } else {
            Screens::Access()->recreate_current();
            show_notice(_("Place of the author's G-code.\nTry it with Clean now"));
        }
    }

    constexpr auto mounts = std::to_array<const char *>({ N_("On the bed"), N_("On the frame") });
    static_assert(mounts.size() == size_t(wiper::Mount::count));

    constexpr auto value_labels = std::to_array<const char *>({
        N_("Add a row\nNozzle in the middle of it"),
        N_("Last cleaning"),
    });
    constexpr const char *cleaning_text = N_("In progress...");
    constexpr uint8_t last_cleaning = value_labels.size() - 1;

    constexpr NumericInputConfig every_config = {
        .max_value = wiper::max_layers,
        .step = 10,
        .special_value = 0,
        .special_value_str = N_("Never"),
    };
    constexpr NumericInputConfig depth_config = {
        .max_value = 2,
        .step = 0.1f,
        .max_decimal_places = 1,
        .unit = Unit::millimeter,
    };
    constexpr NumericInputConfig passes_config = {
        .min_value = 1,
        .max_value = 20,
    };

    // Pourquoi une ligne est éteinte : deux lignes de ui::why::notice_w points
    constexpr const char *type_first = N_("Choose a wiper\ntype first");
    constexpr const char *place_first = N_("Save the wiper\nposition first");
    constexpr const char *place_wrong = N_("Impossible place:\ncorners or height");
    constexpr const char *not_for_prusa = N_("Not needed with\nthe Prusa brush");
    constexpr const char *bed_only = N_("Only for a wiper\non the bed");
    constexpr const char *no_rows = N_("No row\nsaved");

    template <typename F>
    void modify(F &&f) {
        Saved s = wiper::settings();
        f(s);
        wiper::set_settings(s);
    }

    bool not_printing() {
        if (marlin_client::is_printing()) {
            warn_box(N_("Not while printing."));
            return false;
        }
        return true;
    }

    /// L'action demandée ici, jusqu'à son résultat : un refus se dit (audit du 22/12, n° 11)
    struct {
        Action action;
        uint8_t runs;
        bool pending = false;
    } asked;

    /// Jamais derrière un G-code en cours : la tête partirait seule, bien plus tard (n° 7)
    bool send(Action action) {
        char gcode[12];
        snprintf(gcode, sizeof(gcode), "M2031 S%u", unsigned(action));
        const uint8_t runs = wiper::run_count();
        if (!may_start_measure() || !try_gcode(gcode)) {
            return false;
        }
        asked = { action, runs, true };
        return true;
    }

    /// Un nettoyage demandé ici n'a pas encore fini : « Dernier nettoyage » le dit
    bool cleaning_now() {
        return asked.pending && asked.action == Action::clean;
    }

    /// Change avec tout ce que montrent les valeurs, le nettoyage en cours compris
    uint8_t shown_revision() {
        return uint8_t(wiper::revision() << 1 | cleaning_now());
    }

    /// Une sorte à la place relevée par l'utilisateur ; la brosse de Prusa a sa place, son palpage et ses gestes à elle
    bool own_place() {
        const wiper::Kind kind = wiper::settings().kind;
        return kind == wiper::Kind::silicone || kind == wiper::Kind::brush;
    }

    bool chosen() {
        return wiper::settings().kind != wiper::Kind::none;
    }

    void answer() {
        using R = wiper::Result;
        switch (wiper::last_result()) {
        case R::none:
        case R::done:
            return;
        case R::not_homed:
            if (confirm(N_("The printer does not know where the head and the bed are.\nHome now? They will move."), style::Tone::neutral, N_("Home the axes"), N_("Not now")) && may_start_measure()) {
                (void)try_gcode("G28 P I"); // comme « Déplacer les axes »
            }
            return;
        case R::not_placed:
            warn_box(N_("Save the wiper position first."));
            return;
        case R::ceiling: // à la demande, le plateau est vide : seule la course en bas manque
        case R::print_near:
        case R::failed:
            if (asked.action == Action::clean) {
                warn_box(wiper::last_result() == R::failed ? N_("The cleaning did not finish. Check that nothing blocks the head, then try again.")
                                                           : N_("The bed is too low. Raise it a little with Move axes, then try again."));
                return;
            }
            warn_box(asked.action == Action::add_row ? N_("Set the wiper position first, then put the nozzle in it. Four rows at most.") : N_("The action did not finish. Try again."));
            return;
        }
    }

    const char *result_text() {
        using R = wiper::Result;
        switch (wiper::last_cleaning()) {
        case R::none:
            return N_("None");
        case R::done:
            return N_("Done");
        case R::not_placed:
            return N_("No position");
        case R::ceiling:
            return N_("Print too tall");
        case R::print_near:
            return N_("Print too close");
        case R::not_homed:
            return N_("Not homed");
        case R::failed:
            return N_("Failed");
        }
        return "";
    }

    void print_value(uint8_t which, const std::span<char> &out) {
        const Saved s = wiper::settings();
        switch (which) {
        case 0:
            snprintf(out.data(), out.size(), "%u/%u", unsigned(s.rows), unsigned(wiper::max_rows));
            return;
        default:
            ui::copy_tr(out, cleaning_now() ? cleaning_text : result_text());
        }
    }

} // namespace

namespace {
    void leave_prusa_brush() {
        if (wiper::settings().kind == wiper::Kind::prusa && confirm(N_("Is the Prusa brush removed?\nIf it is still there, Prusa keeps using it at the start of each print."), style::Tone::neutral, N_("It is removed"), N_("It is still there"))) {
            config_store().nozzle_cleaner_lite_installed.set(false);
        }
    }
} // namespace

MI_WIPER::MI_WIPER()
    : MenuLink(N_("Nozzle wiper\nCleans every few layers"), &img::brush_16x16) {}

void MI_WIPER::click(IWindowMenu &) {
    open_screen<ScreenWiper>();
}

MI_WIPER_KIND::MI_WIPER_KIND()
    : MenuItemSelectMenu(_("Wiper type")) {
    SetIconId(&img::brush_16x16);
    set_current_item(kind_index());
}

int MI_WIPER_KIND::item_count() const {
    return kind_count;
}

string_view_utf8 MI_WIPER_KIND::build_item_text(int index, StringViewUtf8ParamBase &) const {
    if (index >= preset_first && index < preset_first + preset_count) {
        return preset_name(known_presets[index - preset_first]);
    }
    return _(kinds[size_t(index < preset_first ? index : index - preset_count)]);
}

bool MI_WIPER_KIND::on_item_selected(const OnItemSelectedArgs &args) {
    if (!not_printing()) {
        return false;
    }
    // La brosse de Prusa : le même réglage que « Matériel », Prusa s'en sert au départ (audit du 22/12, n° 6)
    if (args.new_index >= preset_first && args.new_index < preset_first + preset_count) {
        choose(known_presets[args.new_index - preset_first]);
        return true;
    }
    const auto kind = wiper::Kind(args.new_index < preset_first ? args.new_index : args.new_index - preset_count);
    const bool was_prusa = wiper::settings().kind == wiper::Kind::prusa, is_prusa = kind == wiper::Kind::prusa;
    if (is_prusa && !was_prusa) {
        config_store().nozzle_cleaner_lite_installed.set(true);
    } else if (!is_prusa) {
        leave_prusa_brush();
    }
    wiper::set_settings(wiper::with_preset(wiper::settings(), kind));
    Screens::Access()->recreate_current(); // toutes les lignes ont pu changer
    return true;
}

MI_WIPER_MORE::MI_WIPER_MORE()
    : MenuItemSelectMenu(_("More wipers\nPlaces from their authors")) {
    SetIconId(&img::folder_full_16x16);
    set_current_item(preset_index(more_presets) + 1);
}

int MI_WIPER_MORE::item_count() const {
    return int(more_presets.size()) + 1;
}

string_view_utf8 MI_WIPER_MORE::build_item_text(int index, StringViewUtf8ParamBase &) const {
    return index == 0 ? _("None") : preset_name(more_presets[size_t(index - 1)]);
}

bool MI_WIPER_MORE::on_item_selected(const OnItemSelectedArgs &args) {
    if (args.new_index == 0 || !not_printing()) {
        return false; // « Aucun » : le type se choisit au-dessus
    }
    choose(more_presets[size_t(args.new_index - 1)]);
    return true;
}

MI_WIPER_EVERY::MI_WIPER_EVERY()
    : WiSpin(wiper::settings().every, every_config, _("While printing\nEvery N layers, if there is room"), &img::print_16x16) {}

void MI_WIPER_EVERY::OnClick() {
    modify([this](Saved &s) { s.every = uint16_t(std::lround(value())); });
}

MI_WIPER_MOUNT::MI_WIPER_MOUNT()
    : MenuItemSelectMenu(_("Mounted")) {
    SetIconId(&img::heatbed_16x16);
    set_current_item(int(wiper::settings().mount));
}

int MI_WIPER_MOUNT::item_count() const {
    return int(mounts.size());
}

string_view_utf8 MI_WIPER_MOUNT::build_item_text(int index, StringViewUtf8ParamBase &) const {
    return _(mounts[size_t(index)]);
}

bool MI_WIPER_MOUNT::on_item_selected(const OnItemSelectedArgs &args) {
    if (!not_printing()) {
        return false;
    }
    modify([&args](Saved &s) { s.mount = wiper::Mount(args.new_index); });
    Screens::Access()->recreate_current(); // la hauteur et l'enfoncement ne servent que sur le plateau
    return true;
}

MI_WIPER_MOVE::MI_WIPER_MOVE()
    : MenuLink(N_("Move axes\nBring the nozzle to the wiper"), &img::move_16x16) {}

void MI_WIPER_MOVE::click(IWindowMenu &) {
    if (not_printing()) {
        open_screen<ScreenMove>();
    }
}

MI_WIPER_GUIDE::MI_WIPER_GUIDE()
    : MenuLink(N_("Set the position\nStep by step, by hand or arrows"), &img::wizard_16x16) {}

void MI_WIPER_GUIDE::click(IWindowMenu &) {
    if (not_printing()) {
        open_screen<ScreenWiperGuide>();
    }
}

MI_WIPER_VALUE::MI_WIPER_VALUE(uint8_t which)
    : WI_LAMBDA_LABEL_t(_(value_labels[which]), [which](const std::span<char> &buffer) { print_value(which, buffer); })
    , which(which)
    , revision(shown_revision()) {
    SetIconId(which == last_cleaning ? &img::info_16x16 : &img::move_16x16);
}

void MI_WIPER_VALUE::click(IWindowMenu &) {
    if (which == last_cleaning) {
        return;
    }
    (void)send(Action::add_row);
}

void MI_WIPER_VALUE::Loop() {
    if (const uint8_t now = shown_revision(); revision != now) {
        revision = now;
        InValidateExtension();
    }
}

MI_WIPER_ROWS_CLEAR::MI_WIPER_ROWS_CLEAR()
    : MenuLink(N_("Clear rows\nWipes in zigzag instead"), &img::reset_16x16, expands_t::no) {}

void MI_WIPER_ROWS_CLEAR::click(IWindowMenu &) {
    if (confirm(N_("Forget the saved rows?"), style::Tone::danger, N_("Forget the rows"), N_("Keep the rows"))) {
        (void)send(Action::clear_rows);
    }
}

MI_WIPER_DEPTH::MI_WIPER_DEPTH()
    : WiSpin(wiper::settings().depth / 10.f, depth_config, _("Depth\nBelow the saved height"), &img::nozzle_16x16) {}

void MI_WIPER_DEPTH::OnClick() {
    modify([this](Saved &s) { s.depth = uint8_t(std::lround(value() * 10)); });
}

MI_WIPER_PASSES::MI_WIPER_PASSES()
    : WiSpin(wiper::settings().passes, passes_config, _("Passes\nBack and forth"), &img::transfer_icon_16x16) {}

void MI_WIPER_PASSES::OnClick() {
    modify([this](Saved &s) { s.passes = uint8_t(std::lround(value())); });
}

MI_WIPER_TEST::MI_WIPER_TEST()
    : MenuLink(N_("Clean now\nStay near the power switch"), &img::brush_16x16, expands_t::no) {}

void MI_WIPER_TEST::click(IWindowMenu &) {
    // La garde d'abord : pas de question pour un nettoyage qui serait refusé. « Non » d'office (audit du 22/12, n° 8)
    if (may_start_measure() && confirm(N_("Is the bed empty?\nAny print left on it would hit the head."), style::Tone::warning, N_("The bed is empty"), N_("Not now"))) {
        (void)send(Action::clean);
    }
}

ScreenWiper::ScreenWiper()
    : BasicScreenMenu(_("Nozzle wiper")) {
    asked.pending = false; // demandée avant de quitter l'écran : sa suite ne vaut plus
    enable_lines();
}

/// Une ligne sans effet pour l'essuyeur choisi est éteinte (la brosse de Prusa a sa place et ses gestes à elle) ; aussi, pendant une
/// impression, celles qui bougent la tête ou changent sa place, et leur toucher le dit (audit du 22/12, n° 129)
void ScreenWiper::enable_lines() {
    const bool printing = marlin_client::is_printing();
    const auto when_idle = [printing](IWindowMenuItem &item, bool useful, const char *why = nullptr) {
        enable_or_say(item, useful && !printing, useful ? ui::why::printing : why);
    };
    const Saved s = wiper::settings();
    const bool own = own_place(), bed = own && s.mount == wiper::Mount::bed;
    constexpr uint8_t corners = Saved::corner_a | Saved::corner_b;
    const uint8_t need = s.mount == wiper::Mount::bed ? corners | Saved::height : corners;
    const char *const no_own = chosen() ? not_for_prusa : type_first;
    const char *const no_bed = own ? bed_only : no_own;
    when_idle(Item<MI_WIPER_KIND>(), true);
    when_idle(Item<MI_WIPER_MORE>(), !more_presets.empty(), N_("None for\nthis printer yet"));
    when_idle(Item<MI_WIPER_TEST>(), wiper::placed(s), !chosen() ? type_first : (s.known & need) == need ? place_wrong
                                                                                                         : place_first);
    when_idle(Item<MI_WIPER_MOUNT>(), own, no_own);
    when_idle(Item<MI_WIPER_MOVE>(), own, no_own);
    when_idle(Item<MI_WIPER_GUIDE>(), chosen(), type_first);
    when_idle(Item<MI_WIPER_VALUE_N<0>>(), own, no_own);
    when_idle(Item<MI_WIPER_ROWS_CLEAR>(), own && s.rows, own ? no_rows : no_own);
    // Ceux-ci valent aussi pour l'impression en cours
    enable_or_say(Item<MI_WIPER_EVERY>(), chosen(), type_first);
    enable_or_say(Item<MI_WIPER_VALUE_N<last_cleaning>>(), chosen(), type_first);
    enable_or_say(Item<MI_WIPER_DEPTH>(), bed, no_bed);
    enable_or_say(Item<MI_WIPER_PASSES>(), own, no_own);
}

void ScreenWiper::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP && asked.pending && wiper::run_count() != asked.runs && !GetFirstDialog()) {
        asked.pending = false;
        answer();
    }
    if (event == GUI_event_t::LOOP) {
        enable_lines();
    }
    BasicScreenMenu::windowEvent(sender, event, param);
}

} // namespace od3d
