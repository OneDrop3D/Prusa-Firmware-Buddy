/// @file
#include <screen_menu_temperature_and_fans.hpp>

#include <common/marlin_client.hpp>
#include <img_resources.hpp>
#include <printers.h>

#include <option/has_htcontroller.h>
#include <option/has_od3d_ui.h>

ScreenMenuTemperatureAndFans::ScreenMenuTemperatureAndFans()
    : ScreenMenuTemperatureAndFansBase {
        _("TEMPERATURE & FANS"),
    } {
    EnableLongHoldScreenAction();

#if (!PRINTER_IS_PRUSA_MINI())
    header.SetIcon(&img::temperature_white_16x16);
#endif // PRINTER_IS_PRUSA_MINI()

#if HAS_OD3D_UI() // OneDrop3D : une icône par ligne, la même que dans « Paramètres »
    Item<MI_NOZZLE_TARGET_TEMP>().SetIconId(&img::nozzle_16x16);
    Item<MI_HEATBED>().SetIconId(&img::heatbed_16x16);
    Item<MI_PRINTFAN>().SetIconId(&img::fan_16x16);
    #if XBUDDY_EXTENSION_VARIANT_IS_STANDARD()
    Item<MI_XBUDDY_EXTENSION_COOLING_FANS>().SetIconId(&img::turbine_16x16);
    Item<MI_XBUDDY_EXTENSION_COOLING_FANS_CONTROL_MAX>().SetIconId(&img::turbine_16x16);
    Item<MI_XBE_FILTRATION_FAN>().SetIconId(&img::fan_16x16);
    #endif
    Item<MI_TEMPERATURE_AND_FANS_COOLDOWN>().SetIconId(&img::temperature_16x16);
#endif

    Item<MI_TEMPERATURE_AND_FANS_COOLDOWN>().set_is_hidden(marlin_client::is_printing());
    Item<MI_TEMPERATURE_AND_FANS_COOLDOWN>().callback = [this] {
        for (auto tool : PhysicalToolIndex::all()) {
            marlin_client::set_target_nozzle(0, tool);
        }
        marlin_client::set_target_bed(0);
        marlin_client::set_fan_speed(0);
        Item<MI_HEATBED>().set_value(0);
        Item<MI_PRINTFAN>().set_value(0);
#if HAS_HTCONTROLLER()
        // Also while a fault holds the heater or the controller is lost: a controller that is back resumes the target
        marlin_client::inject(GCodeLiteral("M141 S0"));
        Item<MI_CHAMBER_TARGET_TEMP>().set_value(0);
#endif
    };
}
