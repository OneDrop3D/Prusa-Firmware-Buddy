/// @file
#include "transition_od3d.hpp"
#include "mi_transition_od3d.hpp"
#include "perf_od3d.hpp"
#include "sleep_gui_od3d.hpp"

#include <feature/od3d/store_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <option/has_leds.h>
#include <timing.h>
#include <utility>

#if HAS_LEDS()
    #include <leds/led_manager.hpp>
#endif

namespace od3d::transition {

bool is_dark = false;

namespace {

    bool armed = false;
    uint32_t since_ms = 0;

    void apply_backlight() {
#if HAS_LEDS()
        leds::LEDManager::instance().refresh_lcd_backlight();
#endif
    }

    void relight() {
        if (std::exchange(is_dark, false)) {
            perf::note_black(ticks_ms() - since_ms);
            apply_backlight();
        }
    }

} // namespace

void arm() {
    armed = true;
}

bool dark() {
    return is_dark;
}

void check_cap() {
    if (over_cap(ticks_ms(), since_ms)) {
        relight();
    }
}

Scope::Scope(bool whole) {
    const bool was_armed = std::exchange(armed, false); // un armement ne survit jamais à un dessin
    if (!was_armed) {
        return; // redessin partiel, dialogue, premier écran après le démarrage (écran d'erreur) : od3d_store pas lu
    }
    if (whole) {
        perf::note_whole(); // un changement de page d'un écran de Prusa est aussi une ligne whole=1
    }
    if (wants_dark(Mode(od3d_store().od3d_transition.get()), was_armed, whole, sleep::screen_off())) {
        since_ms = ticks_ms();
        is_dark = true;
        apply_backlight();
    }
}

Scope::~Scope() {
    relight();
}

} // namespace od3d::transition

namespace od3d {

namespace {
    constexpr const char *transition_items[] = {
        N_("Flash"),
        N_("Direct"),
    };
} // namespace

MI_TRANSITION::MI_TRANSITION()
    : MenuItemSwitch(_("Page change\nFlash: screen off while the page is drawn"), transition_items,
        size_t(od3d_store().od3d_transition.get() == uint8_t(transition::Mode::flash) ? 0 : 1)) {
    SetIconId(&img::settings_16x16);
}

bool MI_TRANSITION::on_item_selected(const OnItemSelectedArgs &args) {
    od3d_store().od3d_transition.set(uint8_t(args.new_index == 0 ? transition::Mode::flash : transition::Mode::direct));
    return MenuItemSwitch::on_item_selected(args);
}

} // namespace od3d
