/// @file
#include "ui_sounds_od3d.hpp"

#include "store_od3d.hpp"

#include <atomic>
#include <hwio.h>
#include <sound.hpp>

namespace od3d::ui_sounds {

namespace {

    constexpr uint8_t none = 0xff;
    constexpr uint8_t stop_request = 0xfe;

    std::atomic<uint8_t> pending = none; ///< Cue demandé par une tâche, pris par l'interruption
    std::atomic<uint8_t> pending_level = uint8_t(Level::off);

    // Seulement dans l'interruption de 1 ms
    Player player;
    float vol = 0.f;

} // namespace

bool play(Cue cue) {
    const uint8_t setting = od3d_store().od3d_ui_sounds.get();
    const Level l = level(setting);
    if (l == Level::off || (cue == Cue::tap && !click(setting)) || sound::get_mode() == SoundMode::silent) {
        return false;
    }
    pending_level = uint8_t(l);
    pending = uint8_t(cue);
    return true;
}

void preview(Cue cue) {
    pending_level = uint8_t(preview_level(od3d_store().od3d_ui_sounds.get()));
    pending = uint8_t(cue);
}

void stop() {
    pending = stop_request;
}

void update_1ms(bool prusa_busy) {
    if (const uint8_t p = pending.exchange(none); p != none) {
        if (p == stop_request) {
            player.stop();
        } else if (!prusa_busy) {
            player.start(Cue(p));
            vol = volume(Level(pending_level.load()));
        }
    }
    if (prusa_busy) {
        player.stop();
        return;
    }
    if (const std::optional<Note> n = player.tick()) {
        if (n->hz) {
            hwio_beeper_tone2(n->hz, tone_ms(*n), vol); // le buzzer s'arrête seul au bout de tone_ms (hwio_update_1ms)
        } else {
            hwio_beeper_notone();
        }
    }
}

} // namespace od3d::ui_sounds
