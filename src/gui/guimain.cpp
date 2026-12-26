#include "DialogHandler.hpp"
#include "display.hpp"
#include "gui_time.hpp"
#include "gui.hpp"
#include "Jogwheel.hpp"
#include "knob_event.hpp"
#include "language_eeprom.hpp"
#include "marlin_client.hpp"
#include <screen_error.hpp>
#include "screen_home.hpp"
#include <option/has_loadcell.h>
#include <option/has_mmu2.h>
#include <option/has_nozzle_thermal_compensation.h>
#include <option/has_od3d_ui.h>
#if HAS_OD3D_UI()
    #include <gui/od3d/prusa_text_od3d.hpp>
    #include <gui/od3d/screen_home_od3d.hpp> // OneDrop3D : interface G
    #include <gui/od3d/screen_printing_od3d.hpp> // OneDrop3D : écran éteint pendant l'impression
    #include <gui/od3d/sleep_gui_od3d.hpp>
    #include <gui/od3d/screen_calib_assistant_od3d.hpp> // OneDrop3D : assistant de calibration
    #include <gui/od3d/screen_themes_od3d.hpp> // OneDrop3D : thème de l'interface (personnel compris)
    #include <feature/od3d/ui_sounds_od3d.hpp> // OneDrop3D : sons de l'interface
#endif
#include "screen_move_z.hpp"
#include "ScreenFactory.hpp"
#include "ScreenHandler.hpp"
#include "ScreenShot.hpp"
#include "sound.hpp"
#include "tasks.hpp"
#include <config_store/store_instance.hpp>
#include <crash_dump/dump.hpp>
#include <screen_splash.hpp>
#include <wdt.hpp>
#include <feature/factory_reset/factory_reset.hpp>

#include <feature/activity_tracker/activity_tracker.hpp>

#include <option/has_leds.h>
#if HAS_LEDS()
    #include <leds/led_manager.hpp>
#endif

#include <gui/screen/initial/screen_crash_dump.hpp>
#include <gui/screen/initial/screen_print_readiness.hpp>
#include <gui/screen/initial/screen_initial_network_setup.hpp>
#include <gui/screen_printer_setup.hpp>
#include <gui/screen/initial/screen_welcome.hpp>
#include <gui/screen/screen_printer_type_changed.hpp>

#include <option/developer_mode.h>

#include <option/has_power_panic.h>
#if HAS_POWER_PANIC()
    #include "power_panic.hpp"
#endif

#include <option/has_emergency_stop.h>
#if HAS_EMERGENCY_STOP()
    #include <gui/screen/initial/screen_emergency_stop_consent.hpp>
#endif

#include <option/has_ht_hotend.h>
#if HAS_HT_HOTEND()
    #include <gui/screen/initial/screen_hotend_type_changed.hpp>
#endif

#include <option/has_selftest.h>
#if HAS_SELFTEST()
    #include <screen_menu_selftest_snake.hpp>
#endif

#include <option/has_heatbed_screws_during_transport.h>
#if HAS_HEATBED_SCREWS_DURING_TRANSPORT()
    #include <gui/screen/initial/screen_remove_heatbed_screws.hpp>
#endif

#include <option/has_touch.h>
#if HAS_TOUCH()
    #include <gui/screen/initial/screen_touch_driver_failed.hpp>
#endif

#include <option/has_translations.h>
#include <feature/od3d/store_od3d.hpp>
#include <feature/od3d/crash_od3d.hpp>
#if HAS_TRANSLATIONS()
    #include <gui/screen_menu_languages.hpp>
#endif

Jogwheel jogwheel;

void gui_error_run(void) {
    gui_init();

    // This is not safe, because resource file could be corrupted
    // gui_error_run executes before bootstrap so resources may not be up to date resulting in artefects
    display::enable_resource_file();

    LangEEPROM::getInstance(); // Initialize language EEPROM value

    // Handle factory reset before setting up the error screen
    switch (crash_dump::message_get_type()) {

    case crash_dump::MsgType::FACTORY_RESET:
        if (od3d::crash::message_fresh()) { // OneDrop3D : jamais deux fois pour la même demande (boucle d'effacement)
            FactoryReset::perform_internal();
        }
        break;

    case crash_dump::MsgType::RSOD:
        // Don't show the "crash detected. Save to USB?" screen.
        // RSODs are "expected" errors. The dump can still be exported through the menu item if needed
        crash_dump::dump_set_exported();
        break;

    default:
        break;
    }

    screen_node screen_initializer { ScreenFactory::Screen<ScreenError> };
    Screens::Init(screen_initializer);

    // Mark everything as displayed
    crash_dump::message_set_displayed();
    crash_dump::dump_set_displayed();

#if HAS_LEDS()
    leds::LEDManager::instance().init();
#endif

    while (true) {
        gui::TickLoop();

#if HAS_LEDS()
        leds::LEDManager::instance().update();
#endif

        Screens::Access()->Loop();
        gui_bare_loop();
    }
}

namespace {

/// \returns whether the initial screens and wizards are to be presented
[[nodiscard]] bool init_screens() {
    Screens::Init(ScreenFactory::Screen<ScreenSplash>);

#if HAS_OD3D_UI()
    od3d::apply_stored_theme(); // avant nos premiers écrans (thème personnel compris)
    // OneDrop3D : notre accueil (interface G) remplace celui de Prusa au bas de la pile
    Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<od3d::ScreenHome>);
#else
    Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<screen_home_data_t>);
#endif

#if HAS_POWER_PANIC()
    // don't present any screen or wizard if there is a powerpanic pending
    if (power_panic::state_stored()) {
        return false;
    }
#endif

#if DEVELOPER_MODE()
    // #error dead code found by automatic analyses (see BFW-5461)
    // don't present any screen or wizard
    return false;
#endif

    return true;
}

/// Queues the initial screens under the current one. The screen queued last is shown first.
/// To be called when the start-up has found the hardware: the print readiness depends on it.
/// OneDrop3D: not inlined, gui_run() would keep its 136 bytes of stack for ever
[[gnu::noinline]] void queue_initial_screens() {
#if HAS_OD3D_UI() && HAS_LOADCELL() && HAS_MMU2() // INDX : pas de proposition au démarrage (assistant par le menu)
    // OneDrop3D : calibrations nouvelles ou changées par ce firmware, une seule fois ; empilé en premier, il s'ouvre
    // après les écrans de première mise en route de Prusa (sur une imprimante neuve, ses tests d'abord)
    if (od3d::calibration_prompt_at_boot()) {
        Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<od3d::ScreenCalibAssistant>);
    }
#endif

    if (ScreenPrintReadiness::should_show()) {
        Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<ScreenPrintReadiness>);
    }

    if (ScreenCrashDump::should_show()) {
        Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<ScreenCrashDump>);
    }

#if HAS_EMERGENCY_STOP()
    if (ScreenEmergencyStopConsent::should_show()) {
        Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<ScreenEmergencyStopConsent>);
    }
#endif

    bool should_show_welcome_screen = false;

#if HAS_SELFTEST()
    if (ScreenMenuSTSWizard::should_show()) {
        Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<ScreenMenuSTSWizard>);
        should_show_welcome_screen = true;
    }
#endif

#if HAS_HEATBED_SCREWS_DURING_TRANSPORT()
    if (ScreenRemoveHeatbedScrews::should_show()) {
        Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<ScreenRemoveHeatbedScrews>);
    }
#endif

    if (ScreenInitialNetworkSetup::should_show()) {
        Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<ScreenInitialNetworkSetup>);
        should_show_welcome_screen = true;
    }

#if HAS_HT_HOTEND()
    if (ScreenHotendTypeChanged::should_show()) {
        Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<ScreenHotendTypeChanged>);
    }
#endif

    if (ScreenPrinterSetup::should_show()) {
        Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<ScreenPrinterSetup>);
        should_show_welcome_screen = true;
    }

    if (should_show_welcome_screen) {
        Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<ScreenWelcome>);
    }

    if (ScreenPrinterTypeChanged::should_show()) {
        Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<ScreenPrinterTypeChanged>);
    }

#if HAS_TOUCH()
    if (ScreenTouchDriverFailed::should_show()) {
        Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<ScreenTouchDriverFailed>);
    }
#endif

#if HAS_TRANSLATIONS()
    if (ScreenInitialLanguageSelection::should_show()) {
        Screens::Access()->PushBeforeCurrent(ScreenFactory::Screen<ScreenInitialLanguageSelection>);
    }
#endif
}

} // namespace

void gui_run(void) {
    gui_init();

    gui::knob::RegisterHeldLeftAction(TakeAScreenshot);
    gui::knob::RegisterLongPressScreenAction([]() {
        // OneDrop3D (interface G) : l'appui long est le retour dans les menus qui l'ont (Réglages, Infos, Système…) ; sur
        // l'accueil seulement, il ouvre toujours Déplacer Z, comme chez Prusa
        Screens &screens = *Screens::Access();
#if HAS_OD3D_UI()
        const bool home = screens.IsScreenOpened<od3d::ScreenHome>(); // celui de Prusa n'est jamais ouvert (init_screens) : le nommer garderait tout son code
#else
        const bool home = screens.IsScreenOpened<screen_home_data_t>();
#endif
#if HAS_OD3D_UI()
        if ((home || screens.IsScreenOpened<od3d::ScreenPrinting>()) && marlin_client::is_printing()) {
            // UI-49 : Prusa n'ouvre pas Déplacer Z pendant une impression. Retour du 16/12 : l'appui long éteint l'écran et
            // les lumières, l'impression continue (un toucher ou la molette rallume)
            if (!od3d::sleep::dim_now(true)) {
                od3d::ui::say_print_lock();
            }
            return;
        }
#endif
        if (home) {
            screens.Open(ScreenFactory::Screen<ScreenMoveZ>);
        } else if (!screens.Get()->GetFirstDialog()) {
            screens.close_screen();
        }
    });

    const bool present_initial_screens = init_screens();

    // TIMEOUT variable getting value from EEPROM when EEPROM interface is initialized
    if (config_store().menu_timeout.get()) {
        Screens::Access()->EnableMenuTimeout();
    } else {
        Screens::Access()->DisableMenuTimeout();
    }

    Screens::Access()->Loop();
#if HAS_LEDS()
    leds::LEDManager::instance().init();
#endif
    // Show bootstrap screen untill firmware initializes
    TaskDeps::provide(TaskDeps::Dependency::gui_display_ready);
    while (!TaskDeps::check(TaskDeps::Tasks::bootstrap_screen_done)) {
        gui_bare_loop();
    }

    marlin_client::init();

#if HAS_OD3D_UI()
    // OneDrop3D : les ressources sont installées (illustrations du thème, 1er démarrage après une mise à jour)
    od3d::apply_stored_theme();
    od3d::take_prusa_texts();
#endif
    if (present_initial_screens) {
        queue_initial_screens();
    }

    // Close bootstrap screen, open home screen
    Screens::Access()->close_screen();

#if HAS_OD3D_UI()
    if (!od3d::ui_sounds::play(od3d::ui_sounds::Cue::boot)) // OneDrop3D : la mélodie de démarrage, sinon le bip de Prusa
#endif
        sound::play(SoundType::start);

    buddy::ActivityTracker::instance().activity_ping();

    TaskDeps::provide(TaskDeps::Dependency::gui_ready);

    // Do one initial screen loop to close the screen_splash_t and open the screen_home_t
    // Otherwise, some FSM dialogs might possibly open over the splash screen in  DialogHandler::Access().Loop();
    // and then be immediately closed.
    // BFW-6193
    Screens::Access()->Loop();

    // TODO make some kind of registration
    while (1) {
        gui::TickLoop();

        Screens::Access()->Loop();
        DialogHandler::Access().Loop();

        gui_loop();
    }
}
