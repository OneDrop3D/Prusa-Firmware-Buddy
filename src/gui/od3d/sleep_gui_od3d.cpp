/// @file
#include "sleep_gui_od3d.hpp"
#include "knob_marker_od3d.hpp"
#include "thumb_prep_od3d.hpp"
#include "op_status_gui_od3d.hpp"
#include "screen_files_od3d.hpp"
#include "screen_home_od3d.hpp"
#include "screen_printing_od3d.hpp"
#include "screen_temperatures_od3d.hpp"
#include "screen_update_od3d.hpp"
#include "widgets_od3d.hpp"

#include <feature/activity_tracker/activity_tracker.hpp>
#include <feature/od3d/home_od3d.hpp>
#include <feature/od3d/sleep_od3d.hpp>
#include <feature/od3d/stylo_od3d.hpp>

#include <ScreenHandler.hpp>
#include <gui.hpp>
#include <common/marlin_vars.hpp>
#include <display.hpp>
#include <marlin_client.hpp>
#include <option/has_door_sensor.h>
#include <option/has_serial_print.h>
#include <timing.h>
#include <transfers/monitor.hpp>
#include <utils/timing/rate_limiter.hpp>
#if HAS_DOOR_SENSOR()
    #include <buddy/door_sensor.hpp>
#endif
#include <option/has_loadcell.h>
#include <feature/od3d/update_od3d.hpp>
#include <option/has_mmu2.h>
#if HAS_LOADCELL() && HAS_MMU2()
    #include <feature/od3d/e_jump_od3d.hpp>
    #include <feature/od3d/nozzle_expansion_od3d.hpp>
    #include <feature/od3d/pa_od3d.hpp>
    #include <feature/od3d/spool_calib_od3d.hpp>
#endif

namespace od3d::sleep {

namespace {

    Idle idle;
    bool dark = false; ///< écran éteint
    RateLimiter<uint32_t> watch_limiter { 100 };

    /// Retour du 16/12 (« quand on change de filament ou autre activité sur l'écran, il faudrait qu'elle arrête de se
    /// mettre en veille ») : un écran qui attend l'utilisateur est une activité. Seuls l'accueil, la grille des fichiers
    /// et l'écran d'impression (fin d'impression comprise) laissent venir la veille. Les écrans de Prusa reviennent seuls
    /// à l'accueil au bout de 30 s (MENU_TIMEOUT_MS) ; les nôtres qui restent ouverts (assistant de bobine, Déplacer
    /// les axes, mesures…) ont coupé ce retour parce qu'ils attendent quelqu'un. Une boîte bloquante (question,
    /// avertissement) aussi. REGL-5 : un menu qui se ferme au délai n'attend personne, même « Fermeture auto. des menus »
    /// sur Non (sinon ni veille, ni coupure des moteurs, ni mise à jour automatique)
    bool screen_waits_for_user() {
        if (gui_get_nesting() > 1) { // 1 : gui_loop() elle-même, d'où gui_step() est appelé (19/12 : avec 0, plus jamais de veille)
            return true;
        }
        const Screens *screens = Screens::Access();
        if (!screens || !screens->Get()) {
            return false;
        }
        if (screens->IsScreenOpened<ScreenUpdate>()) { // 01/01 : elle reste ouverte ; la veille n'attend que le téléchargement
            const update::State state = update::status().state;
            return state == update::State::checking || state == update::State::downloading;
        }
        return !screens->Get()->ClosedOnTimeout() && !screens->IsScreenOpened<ScreenHome>() && !screens->IsScreenOpened<ScreenFiles>()
            && !screens->IsScreenOpened<ScreenPrinting>()
            && !screens->IsScreenOpened<ScreenTemperatures>(); // on y regarde chauffer : ouverte, mais la veille vient
    }

    /// Retour du 16/12 (« quand il fait le test de PA, je ne veux pas que l'écran s'éteigne ») : une mesure à la cellule de
    /// charge est une activité de bout en bout, même entre deux G-codes (chargement, attente, calcul)
    bool measuring() {
#if HAS_LOADCELL() && HAS_MMU2()
        return pa::is_running() || e_jump::is_running() || nozzle_expansion::is_running() || calib::is_running();
#else
        return false;
#endif
    }

    Watch watch() {
        auto &vars = marlin_vars();
        const auto top = vars.peek_fsm_states([](const fsm::States &states) { return states.get_top(); });

        uint8_t fsm = 0;
        bool fsm_busy = false;
        if (top) {
            fsm = static_cast<uint8_t>(top->fsm_type) + 1;
            // L'écran de fin d'impression reste ouvert jusqu'à ce qu'on le quitte : il n'empêche pas la veille
            fsm_busy = top->fsm_type != ClientFSM::Printing
#if HAS_SERIAL_PRINT()
                && top->fsm_type != ClientFSM::Serial_printing
#endif
                ;
        }

        return {
            // is_printing : pause comprise ; T173 : un fichier reçu par PrusaLink ou Connect réveille, et pas de veille pendant
            .busy = marlin_client::is_printing() || vars.is_processing.get() || fsm_busy || transfers::Monitor::instance.id().has_value()
                || measuring(),
            .print_state = static_cast<uint8_t>(vars.print_state.get()),
            .fsm = fsm,
            .usb = vars.media_inserted.get() != 0,
            .mmu = static_cast<uint16_t>(vars.mmu2_state.get() << 8 | vars.mmu2_finda.get()),
#if HAS_DOOR_SENSOR()
            .door_open = buddy::door_sensor().state() == buddy::DoorSensor::State::door_open,
#endif
            .fsm_dim = top && top->fsm_type != ClientFSM::Load_unload ? fsm : uint8_t(0),
            // Le guide du stylo n'ouvre ni machine à états ni alerte : écran éteint, il attendait dans le noir (audit du 25/12, B12)
            .needs_user = (op_status::now().active && op_status::now().need != op_status::Need::none) || stylo::attend_utilisateur(),
        };
    }

    void apply(const Settings &s) {
        const bool want_dark = (idle.asleep() && s.screen) || idle.dimmed(); // éteint pendant l'impression : toujours noir
        if (want_dark != dark) {
            dark = want_dark;
            // Rétroéclairage : LEDManager::update_lcd_brightness lit screen_off() (0 en veille, la luminosité réglée au
            // réveil) ; l'écrire ici effacerait le réglage « Luminosité de l'écran » de Prusa (config_store)
            if (dark) {
                display::fill_rect(GuiDefaults::RectScreen, COLOR_BLACK); // style: écran éteint
                // L'en-tête et les onglets ne sont plus à l'écran : un écran ouvert pendant la veille (impression lancée
                // par le réseau, clé insérée) les sautait au réveil (chrome::kept), et ils restaient noirs
                chrome::forget_all();
            } else {
                if (auto *screen = Screens::Access()->Get()) {
                    screen->Invalidate(); // tout l'écran courant, dialogues compris
                }
            }
        }
        // Éteint pendant l'impression : les lumières aussi, rien d'autre (ni ventilateurs, ni moteurs, ni chauffes)
        publish(s.enabled, (idle.asleep() && s.light) || (idle.dimmed() && !idle.screen_only()), idle.asleep() && s.fans, idle.asleep());
    }

} // namespace

void gui_step() {
    const Settings s = settings();
    const uint32_t now = ticks_ms();
    if (watch_limiter.check(now)) {
        const bool waits = screen_waits_for_user();
        if (waits) {
            idle.keep_awake(now); // repousse la veille automatique ; « Mettre en veille maintenant » marche toujours
        }
        const Watch w = watch();
        idle.step(now, s, w);
        publish_quiet(idle.quiet_ms(now));
        // Retour du 18/12 (« pendant les calibrations l'écran s'éteint ») : Prusa atténue l'écran et la chambre après 2 min
        // sans toucher, sauf en impression (LightDimmer). Ce qui repousse notre veille repousse aussi cette atténuation ;
        // pendant une impression, le réglage de Prusa décide
        if (!idle.asleep() && (waits || (w.busy && !marlin_client::is_printing()))) {
            buddy::ActivityTracker::instance().activity_ping();
        }
        if (const Due due = idle.take_due(now, s); due.motors || due.heaters) {
            request(due);
        }
    }
    if (const int8_t wanted = home::wanted_screen.exchange(home::screen_as_is); wanted != home::screen_as_is) { // T288
        idle.set_screen(now, wanted);
    }
    apply(s);
}

void filter_knob(int32_t &encoder_diff, bool &is_btn, BtnState_t btn) {
    const uint32_t now = ticks_ms();
    thumb_prep::pause(); // un geste : plus de lecture d'avance pendant un instant, sur tous les écrans
    if (dark && (encoder_diff != 0 || is_btn)) {
        knob_marker::light();
    }
    if (is_btn) {
        const bool release = btn == BtnState_t::Released || btn == BtnState_t::HeldAndReleased;
        is_btn = !idle.input(now, release ? Input::button_release : Input::button, dark);
    }
    if (encoder_diff != 0 && idle.input(now, Input::encoder, dark)) {
        encoder_diff = 0;
    }
    knob_marker::filter(encoder_diff, is_btn, btn); // 19/12 : puis le geste qui rallume le repère
}

bool swallow_touch() {
    return idle.input(ticks_ms(), Input::touch, dark);
}

bool screen_off() {
    return dark;
}

bool sleep_now() {
    return idle.sleep_now(ticks_ms());
}

bool dim_now(bool from_button) {
    const bool done = idle.dim_now(marlin_client::is_printing(), from_button);
    apply(settings()); // noir tout de suite : le dessin de ce tour ne repeint pas l'écran
    return done;
}

} // namespace od3d::sleep
