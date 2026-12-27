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

    // Sons du thème : écrits par l'interface pendant que custom_on est faux (au pire, une séquence en cours entend
    // quelques notes du nouveau thème : sans conséquence)
    std::array<Note, theme_notes> custom_notes;
    std::array<uint8_t, size_t(Cue::count) + 1> custom_at {};
    std::atomic<bool> custom_on = false;

} // namespace

void set_theme_sounds(std::span<const Note> notes, std::span<const uint8_t> at) {
    custom_on = false;
    if (notes.empty() || notes.size() > custom_notes.size() || at.size() != custom_at.size() || at.back() > notes.size()) {
        return;
    }
    std::copy(notes.begin(), notes.end(), custom_notes.begin());
    std::copy(at.begin(), at.end(), custom_at.begin());
    custom_on = true;
}

std::span<const Note> notes_for(Cue cue) {
    const size_t c = size_t(cue);
    if (custom_on && c < size_t(Cue::count) && custom_at[c] < custom_at[c + 1] && custom_at[c + 1] <= custom_notes.size()) {
        return std::span<const Note>(custom_notes.data() + custom_at[c], custom_at[c + 1] - custom_at[c]);
    }
    return notes(cue);
}

static bool ask(uint8_t cue) {
    const uint8_t setting = od3d_store().od3d_ui_sounds.get();
    const Level l = level(setting);
    if (l == Level::off || (cue == uint8_t(Cue::tap) && !click(setting)) || sound::get_mode() == SoundMode::silent) {
        return false;
    }
    pending_level = uint8_t(l);
    pending = cue;
    return true;
}

bool play(Cue cue) {
    return ask(uint8_t(cue));
}

bool play(PassCue cue) {
    return ask(uint8_t(cue));
}

void preview(Cue cue) {
    pending_level = uint8_t(preview_level(od3d_store().od3d_ui_sounds.get()));
    pending = uint8_t(cue);
}

void play(ErrorCue cue) {
    pending_level = uint8_t(Level::soft);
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
            player.start(p >= uint8_t(ErrorCue::crash) ? notes(ErrorCue(p)) : p >= uint8_t(PassCue::start) ? notes(PassCue(p))
                                                                                                           : notes_for(Cue(p)));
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
