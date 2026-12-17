/// @file
/// OneDrop3D (demande du 08/12, « rajouter un sound design ») : sons de l'interface joués par le buzzer de la carte
/// (PWM à fréquence réglable, hwio_beeper_tone2). Courtes mélodies originales, non bloquantes : la séquence avance dans
/// l'interruption de 1 ms de Sound (sound.cpp). Rien en mode Silencieux de Prusa ; un son de Prusa (alerte, bip) passe
/// toujours avant et coupe le nôtre. Réglage « Sons de l'interface » dans od3d_store() (od3d_ui_sounds).
/// La partie pure (tables, lecteur, réglage) est testée dans tests/unit/feature/od3d.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace od3d::ui_sounds {

/// Moments sonores ; l'ordre indexe les tables
enum class Cue : uint8_t {
    boot, ///< fin du démarrage (à la place du bip de Prusa)
    confirm, ///< bouton principal (couleur d'accent) touché ou cliqué
    back, ///< retour, annulation
    error, ///< une calibration a échoué
    alert, ///< avertissement avant l'impression (bobine, matière, température)
    print_done, ///< impression terminée
    calib_done, ///< série de calibrations réussie
    tap, ///< clic léger au toucher (coupé par défaut)
    count,
};

enum class Level : uint8_t {
    off,
    soft,
    normal,
    count,
};

/// Une note : fréquence [Hz] (0 = silence) et durée [ms]
struct Note {
    uint16_t hz;
    uint16_t ms;
};

// Mélodies originales (pas de reprise : dépôt public) ; notes entre 392 et 2 637 Hz, là où le buzzer sonne net
inline constexpr Note boot[] { { 784, 70 }, { 1047, 70 }, { 1319, 70 }, { 1175, 90 }, { 1568, 220 } };
inline constexpr Note confirm[] { { 1319, 35 }, { 1760, 60 } };
inline constexpr Note back[] { { 1175, 35 }, { 880, 55 } };
inline constexpr Note error[] { { 523, 110 }, { 0, 40 }, { 392, 220 } };
inline constexpr Note alert[] { { 1397, 70 }, { 0, 70 }, { 1397, 70 }, { 0, 70 }, { 1760, 110 } };
inline constexpr Note print_done[] { { 1047, 90 }, { 1319, 90 }, { 1568, 90 }, { 2093, 140 }, { 0, 60 }, { 1568, 90 }, { 2093, 260 } };
inline constexpr Note calib_done[] { { 1319, 70 }, { 1568, 70 }, { 1976, 180 } };
inline constexpr Note tap[] { { 2637, 6 } };

constexpr std::span<const Note> notes(Cue cue) {
    switch (cue) {
    case Cue::boot:
        return boot;
    case Cue::confirm:
        return confirm;
    case Cue::back:
        return back;
    case Cue::error:
        return error;
    case Cue::alert:
        return alert;
    case Cue::print_done:
        return print_done;
    case Cue::calib_done:
        return calib_done;
    case Cue::tap:
        return tap;
    case Cue::count:
        break;
    }
    return {};
}

/// Sons de l'écran d'erreur : hors de Cue, car un thème ne les change pas et ils se jouent sans lire nos réglages (pas
/// chargés à ce moment). La valeur est la demande passée à l'interruption
enum class ErrorCue : uint8_t {
    crash = 0xfc, ///< plantage du firmware : deux notes, trois fois
    reminder = 0xfd, ///< rappel d'une erreur de chauffe, après l'alarme
};

inline constexpr Note error_crash[] { { 880, 150 }, { 587, 250 }, { 0, 350 }, { 880, 150 }, { 587, 250 }, { 0, 350 }, { 880, 150 }, { 587, 250 } };
inline constexpr Note error_reminder[] { { 880, 200 } };

constexpr std::span<const Note> notes(ErrorCue cue) {
    return cue == ErrorCue::crash ? std::span<const Note>(error_crash) : error_reminder;
}

/// Durée sonore d'une note : 6 ms de silence à la fin des notes longues, pour détacher deux notes voisines
constexpr uint16_t tone_ms(Note n) {
    return n.ms >= 40 ? n.ms - 6 : n.ms;
}

// Réglage enregistré (un octet) : bits 0-1 le niveau, bit 2 le clic au toucher
inline constexpr uint8_t default_setting = uint8_t(Level::soft);

constexpr Level level(uint8_t setting) {
    return Level(std::min<uint8_t>(setting & 0x03, uint8_t(Level::normal)));
}

constexpr bool click(uint8_t setting) {
    return setting & 0x04;
}

constexpr uint8_t with_level(uint8_t setting, Level l) {
    return uint8_t((setting & ~0x03) | (uint8_t(l) & 0x03));
}

constexpr uint8_t with_click(uint8_t setting, bool on) {
    return uint8_t(on ? setting | 0x04 : setting & ~0x04);
}

/// Niveau de « Écouter » (Réglages › Son) : celui choisi, Faible si les sons sont coupés (on demande à entendre)
constexpr Level preview_level(uint8_t setting) {
    return std::max(level(setting), Level::soft);
}

/// Rapport cyclique du buzzer (hwio_beeper_tone2 : 1 = 50 %) ; shortcut: valeurs choisies sans l'entendre, à régler
/// à l'oreille sur la machine
constexpr float volume(Level l) {
    return l == Level::normal ? 0.5f : l == Level::soft ? 0.12f : 0.f;
}

/// Lecteur d'une séquence, avancé toutes les millisecondes ; tick() rend la note à lancer maintenant
class Player {
public:
    constexpr void start(Cue cue) {
        start(notes(cue));
    }

    constexpr void start(std::span<const Note> notes) {
        seq = notes;
        idx = 0;
        left = 0;
    }

    constexpr void stop() {
        seq = {};
    }

    constexpr bool busy() const {
        return !seq.empty();
    }

    constexpr std::optional<Note> tick() {
        if (seq.empty()) {
            return std::nullopt;
        }
        if (left) {
            if (--left) {
                return std::nullopt;
            }
            if (++idx >= seq.size()) {
                seq = {};
                return std::nullopt;
            }
        }
        left = std::max<uint16_t>(seq[idx].ms, 1);
        return seq[idx];
    }

private:
    std::span<const Note> seq;
    size_t idx = 0;
    uint16_t left = 0;
};

/// Sons du thème personnel en place (gui/od3d/theme_perso_od3d.hpp) : les notes du moment c vont de at[c] à at[c + 1]
/// dans notes ; un moment sans note garde le son d'origine. Rien (spans vides) : les sons d'origine partout.
inline constexpr size_t theme_notes = 64;
void set_theme_sounds(std::span<const Note> notes, std::span<const uint8_t> at);

/// Les notes jouées pour cue : celles du thème s'il en a, sinon celles d'origine
std::span<const Note> notes_for(Cue cue);

/// Demande un son (toute tâche, jamais une interruption) ; false s'il ne sera pas joué : sons coupés, clic au toucher
/// coupé, mode Silencieux de Prusa. L'appelant peut alors jouer le son de Prusa d'avant (démarrage, retour).
bool play(Cue cue);

/// Écran d'erreur : au niveau Faible (6 % de rapport cyclique, 17,5 % pour l'alarme de Prusa). Le mode Silencieux se
/// décide avant (crash::ErrorSound)
void play(ErrorCue cue);

/// « Écouter » (Réglages › Son) : joue le son même coupé ou en mode Silencieux, au niveau preview_level()
void preview(Cue cue);

/// Un son de Prusa commence : le nôtre s'arrête (Sound::play)
void stop();

/// Interruption de 1 ms (Sound::update1ms) ; prusa_busy : un son répété de Prusa est en cours, le nôtre attend
void update_1ms(bool prusa_busy);

} // namespace od3d::ui_sounds
