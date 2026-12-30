/// @file
#include "config_clone_menu_od3d.hpp"

#include "confirm_od3d.hpp"
#include "widgets_od3d.hpp"

#include <common/sys.hpp>
#include <feature/od3d/config_clone_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>

namespace od3d {

namespace {

    using config_clone::Result;

    /// Un refus se dit ; vrai : fait
    bool done(Result r) {
        switch (r) {
        case Result::ok:
            return true;
        case Result::no_drive:
            warn_box(N_("Insert a USB drive first."));
            break;
        case Result::no_file:
            warn_box(N_("No OD3D_CONFIG.TXT on the USB drive. Export it first from the other printer."));
            break;
        case Result::write_failed:
            warn_box(N_("The file could not be written. Check the USB drive."));
            break;
        case Result::damaged:
            warn_box(N_("This settings file is damaged. Nothing was changed."));
            break;
        case Result::partial:
            warn_box(N_("The USB drive stopped answering: only some settings were imported. Import them again after the restart."));
            sys_reset();
            break;
        case Result::other_model:
            warn_box(N_("These settings come from another printer model. Nothing was changed."));
            break;
        }
        return false;
    }

} // namespace

MI_CONFIG_EXPORT::MI_CONFIG_EXPORT()
    : MenuLink(N_("Export the settings\nTo copy this printer"), &img::folder_full_16x16, expands_t::no) {}

void MI_CONFIG_EXPORT::click(IWindowMenu &) {
    if (done(config_clone::write_file())) {
        MsgBoxInfo(_("Settings saved in OD3D_CONFIG.TXT: hardware, wiper, vents, filaments, screen.\nNo password and no calibration in it."), Responses_Ok);
    }
}

MI_CONFIG_IMPORT::MI_CONFIG_IMPORT()
    : MenuLink(N_("Import settings\nFrom another printer"), &img::load_16x16, expands_t::no) {}

void MI_CONFIG_IMPORT::click(IWindowMenu &) {
    if (marlin_client::is_printing()
        || !confirm(N_("Replace this printer's settings?\nSame hardware needed. The network and the calibrations stay. The printer then restarts."), style::Tone::warning, N_("Replace"), N_("Keep mine"))) {
        return;
    }
    if (done(config_clone::read_file())) {
        MsgBoxInfo(_("Settings imported.\nIn Nozzle wiper, show its height again. Check the vents before the first print."), Responses_Ok);
        sys_reset(); // les réglages se lisent au démarrage
    }
}

} // namespace od3d
