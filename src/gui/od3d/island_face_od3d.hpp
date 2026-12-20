/// @file
/// OneDrop3D (F1, interface G, UI-10) : ce que montre la pastille « Dynamic Island » de l'en-tête, sans affichage ni
/// lecture de l'imprimante (testé dans tests/unit/feature/od3d). Une seule pastille à la fois, par priorité :
/// 1. un de nos processus (mesure du PA, MPC...), hors de son écran et hors impression : sa chauffe, son
///    chargement et son palpage sont les siens (retour de l'utilisateur, 22/11 : la pastille menait aux températures
///    pendant la mesure du PA) ;
/// 2. l'impression en cours, hors de l'écran Impression : la mesure automatique du PA en fait partie, la pastille mène
///    à l'écran Impression (« Passer », « Arrêter ») et pas à l'écran PA, qui n'arrête pas l'impression (retour du
///    24/11 : « quand il fait le PA (le palpage du PA) on a plus accès au menu pour quitter l'impression ») ;
/// 3. le « Patientez » de Prusa (origine, palpage) réduit ;
/// 4. la buse qui chauffe hors impression et hors machine à états (préchauffage), hors de l'aperçu des températures.
/// Les opérations du filament n'y sont plus (T105) : le bandeau d'état de l'en-tête les montre, sur tous les écrans.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace od3d::island {

enum class Kind : uint8_t {
    none, ///< pas de pastille
    process, ///< un de nos processus : son nom et son étape
    print, ///< impression en cours
    wait, ///< « Patientez » de Prusa réduit
    preheat, ///< buse qui chauffe
};

/// L'anneau tourne (10 images/s) : l'opération n'a pas d'avancement lisible d'un coup d'œil
constexpr bool spins(Kind kind) {
    return kind == Kind::process || kind == Kind::wait;
}

/// Nos processus longs, chacun avec son écran
enum class Process : uint8_t {
    pa, ///< M1994
    min_temp, ///< M1996
    speed_map, ///< M1993
    damping, ///< M1997
    mpc, ///< M306 T
    music, ///< M1991
    hit_test, ///< essai de la sécurité collision
    mmu_usb, ///< M709 S2 : MMU alimenté et muet, mise à jour de son firmware par son USB
    calibration, ///< assistant de calibration (M1989) : le test en cours et « étape/étapes »
    fan_response, ///< M2001
    nozzle_expansion, ///< M2003
    e_jump, ///< M2000
    mmu_speed, ///< M2002 : vitesse de la poulie du MMU, « cycle/cycles »
    mmu_rub, ///< M2007 : test de frottement du MMU, « cycle/cycles » (T188)
};

/// Étape d'un processus, écrite après son nom
enum class Stage : uint8_t {
    busy, ///< le nom seul
    heating,
    probing,
    loading,
    priming,
    step, ///< « 2/5 »
    percent, ///< « 45% »
};

/// État de l'impression, en couleur : orange (en cours), jaune (pause), gris (attente : reprise, chauffe, question),
/// rouge (erreur). Finie ou arrêtée : pas de pastille, elle se ferme dès qu'on quitte son écran (DialogHandler)
enum class Tone : uint8_t {
    normal,
    paused,
    waiting,
    error,
};

inline constexpr uint8_t no_slot = 0xff;
inline constexpr uint16_t no_time = 0xffff;

struct Face {
    Kind kind = Kind::none;
    Tone tone = Tone::normal;
    uint8_t percent = 0; ///< chargement, impression, processus (Stage::percent)
    uint8_t slot = no_slot; ///< processus d'une bobine : emplacement 0 à 4
    Process process = Process::pa;
    Stage stage = Stage::busy;
    uint8_t step = 0; ///< processus : « step/steps »
    uint8_t steps = 0;
    uint16_t minutes = no_time; ///< impression : temps restant [min]
    int16_t current = 0; ///< préchauffage : buse [°C]
    int16_t target = 0;

    constexpr bool operator==(const Face &) const = default;
};

/// Ce qu'on sait de l'imprimante et de l'écran ouvert
struct Inputs {
    Face process; ///< Kind::process : un de nos processus est en cours
    bool on_process_screen = false;

    bool print_fsm = false; ///< machine Printing ouverte (du départ à « Accueil » après la fin)
    bool print_not_started = false; ///< aperçu, questions avant le départ, ou déjà finie : pas de pastille
    bool print_hidden_by_fsm = false; ///< une autre machine à états s'affiche par-dessus (son écran est la priorité)
    bool on_print_screen = false;
    Tone print_tone = Tone::normal;
    uint8_t print_percent = 0;
    uint16_t print_minutes = no_time;

    bool wait_minimized = false;

    bool other_fsm = false; ///< une machine à états autre que l'impression : sa chauffe est la sienne
    bool on_temperatures_screen = false;
    bool nozzle_heating = false; ///< PreheatLatch
    int16_t nozzle = 0;
    int16_t nozzle_target = 0;
};

constexpr Face choose(const Inputs &in) {
    const bool in_print = in.print_fsm && !in.print_not_started;
    if (in.process.kind == Kind::process && !in_print) {
        return in.on_process_screen ? Face {} : in.process;
    }
    if (in_print && !in.print_hidden_by_fsm && !in.on_print_screen) {
        return Face { .kind = Kind::print, .tone = in.print_tone, .percent = in.print_percent > 100 ? uint8_t(100) : in.print_percent, .minutes = in.print_minutes };
    }
    if (in.process.kind == Kind::process) {
        return {}; // mesure de l'impression, sur l'écran Impression (sa ligne du bas montre l'étape) ou sous une autre machine
    }
    if (in.wait_minimized) {
        return Face { .kind = Kind::wait };
    }
    if (!in.print_fsm && in.nozzle_heating && !in.other_fsm && !in.on_temperatures_screen) {
        return Face { .kind = Kind::preheat, .current = in.nozzle, .target = in.nozzle_target };
    }
    return {};
}

/// Caractères que la pastille montre en entier à côté de l'anneau (12 avec l'heure sur 12 h)
inline constexpr size_t pill_chars = 13;

/// Caractères d'un texte UTF-8
constexpr size_t chars_of(const char *utf8) {
    size_t n = 0;
    for (; *utf8; ++utf8) {
        n += (uint8_t(*utf8) & 0xC0) != 0x80;
    }
    return n;
}

/// Texte de la pastille, 12 caractères au plus (la place à côté de l'anneau, l'heure sur 12 h) :
/// « 47 % 1h23 », « 47 % 25min », « II 47 % » (pause), « ! 47 % » (erreur), « 185/215° », et pour un processus son nom
/// puis son étape : « PA 2/5 », « PA chauffe », « Vitesses 45 % ». name : nom traduit du processus (ou « Patientez »),
/// word : mot traduit de son étape (Stage::heating à Stage::priming), short_name : le nom à mettre quand name ne laisse pas
/// la place de l'étape (GUI-4 : elle était coupée)
inline void format_text(const Face &f, char *buf, size_t size, const char *name = "", const char *word = "", const char *short_name = "") {
    constexpr size_t max_chars = 12;
    buf[0] = '\0';
    switch (f.kind) {
    case Kind::none:
        break;
    case Kind::process: {
        char number[12] = "";
        if (f.stage == Stage::step) {
            snprintf(number, sizeof(number), "%d/%d", f.step, f.steps);
            word = number;
        } else if (f.stage == Stage::percent) {
            snprintf(number, sizeof(number), "%d %%", f.percent);
            word = number;
        }
        if (word[0] && short_name[0] && chars_of(name) + 1 + chars_of(word) > pill_chars) {
            name = short_name;
        }
        if (word[0]) {
            snprintf(buf, size, "%s %s", name, word);
        } else {
            snprintf(buf, size, "%s", name);
        }
        break;
    }
    case Kind::wait:
        snprintf(buf, size, "%s", name);
        break;
    case Kind::print: {
        const char *prefix = f.tone == Tone::paused ? "II " : (f.tone == Tone::error ? "! " : "");
        const int n = snprintf(buf, size, "%s%d %%", prefix, f.percent);
        if (f.tone != Tone::normal || f.minutes == no_time || n < 0 || size_t(n) >= size) {
            break;
        }
        char time[12];
        // Comme print_info::format_hm (« 1 h 23 », « 25 min ») : 12 caractères au plus avec « 100 % »
        if (f.minutes >= 6000) {
            snprintf(time, sizeof(time), " %d h", f.minutes / 60);
        } else if (f.minutes >= 60) {
            snprintf(time, sizeof(time), " %d h %02d", f.minutes / 60, f.minutes % 60);
        } else {
            snprintf(time, sizeof(time), " %d min", f.minutes);
        }
        if (size_t(n) + strlen(time) <= max_chars && size_t(n) + strlen(time) < size) {
            strcat(buf, time);
        }
        break;
    }
    case Kind::preheat:
        snprintf(buf, size, "%d/%d\xC2\xB0", f.current, f.target);
        break;
    }
}

/// La buse chauffe-t-elle ? Avec une hystérésis, pour que la pastille n'apparaisse pas à chaque oscillation de la
/// régulation : elle apparaît quand une nouvelle cible est loin au-dessus de la température, et disparaît une fois la
/// cible atteinte, jusqu'à la cible suivante (une buse qui refroidit un peu sous le ventilateur ne la rallume pas).
class PreheatLatch {
public:
    static constexpr int16_t start_below = 5; ///< [°C] sous la cible : elle chauffe vraiment
    static constexpr int16_t reached_below = 2; ///< [°C] sous la cible : atteinte

    constexpr bool update(int16_t current, int16_t target) {
        if (target <= 0) {
            latched_target = 0;
            heating = false;
            return false;
        }
        if (target != latched_target) {
            latched_target = target;
            heating = current < target - start_below;
        } else if (heating && current >= target - reached_below) {
            heating = false;
        }
        return heating;
    }

private:
    int16_t latched_target = 0;
    bool heating = false;
};

} // namespace od3d::island
