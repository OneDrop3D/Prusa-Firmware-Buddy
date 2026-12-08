/// @file
#include "screen_settings_od3d.hpp"

#include "widgets_od3d.hpp"

#include <img_resources.hpp>
#include "menu_items_od3d.hpp"
#include "theme_od3d.hpp"
#include <config_store/store_instance.hpp>
#include <ScreenHandler.hpp>
#include <screen_menu_user_interface.hpp>

namespace od3d {

MI_SET_PRINTING::MI_SET_PRINTING()
    : IWindowMenuItem(_("Printing\nSafety checks, runout, G-code"), &img::print_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_SET_PRINTING::click(IWindowMenu &) {
    open_screen<ScreenSetPrinting>();
}

ScreenSetPrinting::ScreenSetPrinting()
    : BasicScreenMenu(_("Printing")) {}

MI_SET_FILAMENT::MI_SET_FILAMENT()
    : IWindowMenuItem(HAS_MMU2() ? _("Filament and MMU\nSensors, MMU, cutter, OpenPrintTag") : _("Filament\nFilament sensors"), &img::spool_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_SET_FILAMENT::click(IWindowMenu &) {
    open_screen<ScreenSetFilament>();
}

ScreenSetFilament::ScreenSetFilament()
    : BasicScreenMenu(HAS_MMU2() ? _("Filament and MMU") : _("Filament")) {} // INDX : pas de MMU

MI_SET_CHAMBER::MI_SET_CHAMBER()
    : IWindowMenuItem(_("Chamber\nFiltration, lights, camera"), &img::enclosure_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_SET_CHAMBER::click(IWindowMenu &) {
    open_screen<ScreenSetChamber>();
}

ScreenSetChamber::ScreenSetChamber()
    : BasicScreenMenu(_("Chamber")) {}

MI_DIAGNOSTICS::MI_DIAGNOSTICS()
    : IWindowMenuItem(_("Diagnostics\nLogs, crash dump, metrics (support)"), &img::selftest_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_DIAGNOSTICS::click(IWindowMenu &) {
    open_screen<ScreenDiagnostics>();
}

ScreenDiagnostics::ScreenDiagnostics()
    : BasicScreenMenu(_("Diagnostics")) {}

MI_THEME::MI_THEME()
    : MenuItemSelectMenu(_("Theme")) {
    set_current_item(int(theme::from_stored(config_store().od3d_theme.get())));
}

int MI_THEME::item_count() const {
    return int(theme::Id::count);
}

string_view_utf8 MI_THEME::build_item_text(int index, StringViewUtf8ParamBase &) const {
    const theme::Theme &t = theme::get(theme::Id(index));
    return t.translated ? _(t.name) : string_view_utf8::MakeCPUFLASH(t.name); // écuries : leur nom, sans traduction
}

bool MI_THEME::on_item_selected(const OnItemSelectedArgs &args) {
    config_store().od3d_theme.set(uint8_t(args.new_index));
    theme::apply(theme::Id(args.new_index));
    chrome::forget_all(); // le retour et les températures à l'écran sont dans l'ancien thème : à repeindre
    // Les fenêtres gardent les couleurs de leur construction : le menu est recréé, au prochain tour, dans le thème choisi
    Screens::Access()->close_screen();
    Screens::Access()->Open(ScreenFactory::Screen<ScreenMenuUserInterface>);
    return true;
}

} // namespace od3d
