/// @file
/// OneDrop3D : plantages et écrans d'erreur, la logique pure (testée dans tests/unit/feature/od3d). doc/od3d/ERREURS.md
#pragma once

#include <crash_dump/dump.hpp>

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <span>
#include <string_view>
#include <utils/string_builder.hpp>

namespace od3d::crash {

/// Le message en flash n'a pas encore servi. Un message déjà affiché ne dit plus rien du démarrage en cours : ni l'erreur
/// à montrer, ni une réinitialisation d'usine à faire
constexpr bool message_fresh(bool valid, bool displayed) {
    return valid && !displayed;
}

/// Défaut du processeur (bus, instruction, division par zéro) : la RAM est copiée sans passer par _bsod(), donc un vidage
/// neuf sans message neuf. Il faut en écrire un, sinon l'écran montre celui du plantage d'avant
constexpr bool message_missing(bool dump_fresh, bool msg_fresh) {
    return dump_fresh && !msg_fresh;
}

/// Titre de ce message : c'est lui qui le distingue d'un bsod()
inline constexpr char fault_title[] = "HardFault";

/// Une pile abîmée donne un nom de tâche illisible : seulement de l'ASCII imprimable, sur une ligne, à l'écran et dans les
/// rapports (un JSON à l'UTF-8 invalide serait refusé) ; le retour à la ligne de la fin (get_task_name) s'en va
constexpr void keep_printable(std::span<char> text) {
    for (size_t i = 0; i < text.size() && text[i] != '\0'; ++i) {
        if (text[i] == '\n' && (i + 1 == text.size() || text[i + 1] == '\0')) {
            text[i] = '\0';
        } else if (text[i] < 0x20 || text[i] > 0x7e) {
            text[i] = text[i] == '\n' ? ' ' : '?';
        }
    }
}

// Nos codes (doc/od3d/ERREURS.md), déduits du message : aucun appel de Prusa à changer. 60 n'est pas une imprimante de
// Prusa, et Connect ne les reçoit jamais : la flash garde les siens
inline constexpr uint16_t code_our_file = 60901; ///< bsod() dans un de nos fichiers
inline constexpr uint16_t code_prusa_file = 60902; ///< bsod() dans un fichier de Prusa
inline constexpr uint16_t code_fault = 60903; ///< défaut du processeur
inline constexpr uint16_t code_watchdog = 60904; ///< programme bloqué
inline constexpr uint16_t code_stack = 60905; ///< pile d'une tâche dépassée
inline constexpr uint16_t code_memory = 60906; ///< plus de mémoire
inline constexpr uint16_t code_red_screen = 60907; ///< écran rouge sans code de Prusa

constexpr bool is_our_code(uint16_t code) {
    return code / 1000 == 60;
}

/// Notre page, suivie d'un de nos codes
inline constexpr char link[] = "onedrop3d.github.io/e/#";

/// Le code à montrer pour un message en flash : le nôtre pour un plantage ou un écran rouge sans code, sinon celui de
/// Prusa (sa page aide pour le matériel)
constexpr uint16_t shown_code(crash_dump::MsgType type, uint16_t code, std::string_view title, std::string_view message) {
    using crash_dump::MsgType;
    switch (type) {
    case MsgType::IWDGW:
        return code_watchdog;
    case MsgType::STACK_OVF:
        return code_stack;
    case MsgType::BSOD:
        if (title == fault_title) {
            return code_fault;
        }
        if (message.starts_with("Out of heap memory")) { // heap.cpp
            return code_memory;
        }
        return title.find("od3d") != title.npos ? code_our_file : code_prusa_file;
    case MsgType::RSOD:
        return code ? code : code_red_screen;
    case MsgType::FATAL_WARNING:
    case MsgType::FACTORY_RESET:
    case MsgType::EMPTY:
        break;
    }
    return code;
}

/// Ce message est une erreur à rapporter (clé USB, PrintForge)
constexpr bool reportable(crash_dump::MsgType type) {
    using crash_dump::MsgType;
    return type == MsgType::RSOD || type == MsgType::BSOD || type == MsgType::IWDGW || type == MsgType::STACK_OVF;
}

constexpr const char *type_name(crash_dump::MsgType type) {
    using crash_dump::MsgType;
    switch (type) {
    case MsgType::RSOD:
        return "RSOD";
    case MsgType::IWDGW:
        return "IWDGW";
    case MsgType::BSOD:
        return "BSOD";
    case MsgType::STACK_OVF:
        return "STACK_OVF";
    case MsgType::FATAL_WARNING:
    case MsgType::FACTORY_RESET:
    case MsgType::EMPTY:
        break;
    }
    return "";
}

/// La dernière erreur, telle qu'elle sort de l'imprimante. Jamais ici : clé PrusaLink, Wi-Fi, numéro de série, adresse,
/// nom de l'imprimante ou d'un fichier imprimé
struct Report {
    uint32_t id; ///< au hasard, un par erreur : PrintForge y voit s'il l'a déjà montrée
    uint32_t time; ///< UTC, en secondes ; 0 : heure de l'imprimante jamais réglée
    crash_dump::MsgType type;
    uint16_t code; ///< le nôtre, sinon celui de Prusa pour ce modèle
    char title[crash_dump::MSG_TITLE_MAX_LEN];
    char message[crash_dump::MSG_MAX_LEN];
    char version[48]; ///< du firmware qui a planté
    const char *model;
};

/// Le paragraphe ajouté à OD3D_ERR.TXT ; local_time : l'heure à écrire, celle du fuseau de l'imprimante
inline void write_text(StringBuilder &out, const Report &r, time_t local_time) {
    out.append_printf("=== OneDrop3D error %05u ===\nDate: ", r.code);
    if (struct tm t; r.time && gmtime_r(&local_time, &t)) {
        out.append_printf("%04d-%02d-%02d %02d:%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min);
    } else {
        out.append_string("unknown");
    }
    out.append_printf("\nType: %s\nTitle: %s\nMessage: %s\nFirmware: %s\nPrinter: %s\nId: %u\nHelp: https://%s%05u\n\n",
        type_name(r.type), r.title, r.message, r.version, r.model, static_cast<unsigned>(r.id), is_our_code(r.code) ? link : "prusa.io/", r.code);
}

/// Le plus long paragraphe (testé), zéro final compris. Moins d'un secteur de la clé : FatFS passe alors par son propre
/// tampon, jamais par la pile de la tâche, que l'USB ne sait pas lire (CCMRAM, sans DMA)
inline constexpr size_t text_size = 512;

/// Erreur de chauffe, ou peut-être : l'alarme de Prusa est gardée. Seul un code sûrement étranger aux chauffes l'adoucit.
/// Les codes de Prusa : XXYZZ, Y la famille (lib/Prusa-Error-Codes/README.md)
constexpr bool thermal(crash_dump::MsgType type, uint16_t code, std::string_view title) {
    using crash_dump::MsgType;
    if (type == MsgType::IWDGW || type == MsgType::STACK_OVF) {
        return false; // plantage du firmware
    }
    if (type == MsgType::BSOD) {
        // Prusa signale aussi par bsod() de vrais défauts de chauffe (temperature.cpp : contrôleur secteur en surchauffe ou
        // sonde débranchée, « Temps ded ») : le titre commence par le nom du fichier
        for (const std::string_view word : { "temperature", "heat", "hotend", "chamber", "thermal", "bed", "mpc" }) {
            if (title.find(word) != title.npos) {
                return true;
            }
        }
        return false;
    }
    if (type != MsgType::RSOD && type != MsgType::FATAL_WARNING) {
        return true; // message illisible
    }
    const uint16_t c = code % 1000;
    switch (c / 100) {
    case 1: // mécanique
        return c == 140; // risque de brûlure
    case 3: // électronique : prise d'origine, USB et MMU ; le reste touche au courant des chauffes ou à leurs cartes
        return !(c == 301 || c == 304 || c == 305 || c == 306 || c == 307 || c == 310 || (c >= 311 && c <= 318) || c == 323 || c == 324);
    case 5: // système : les cartes qui pilotent une chauffe (plateau, tête, chambre) qui ne répondent plus
        return c <= 503 || (c >= 511 && c <= 522) || c == 539;
    case 4: // connexion
    case 6: // chargeur de démarrage
    case 7: // avertissements
    case 8: // questions de Connect
        return false;
    default: // 2, température ; 0 et 9 : sans code, ou code inconnu
        return true;
    }
}

/// Le son de l'écran d'erreur dans le temps. Plantage : un son doux, une fois, rien en mode Silencieux. Erreur de chauffe :
/// l'alarme de Prusa 10 s, puis un bip doux toutes les 30 s jusqu'à la molette, en mode Silencieux aussi (buse brûlante)
class ErrorSound {
public:
    enum class Do : uint8_t {
        nothing,
        crash,
        alarm,
        alarm_stop,
        reminder,
    };

    static constexpr uint32_t alarm_ms = 10'000;
    static constexpr uint32_t reminder_ms = 30'000;

    static constexpr uint32_t crash_ms = 1'900; ///< la mélodie du plantage (ui_sounds::error_crash) : « couper le son » reste affiché jusque-là

    constexpr Do start(bool is_thermal, bool silent_mode, uint32_t now) {
        phase = is_thermal ? Phase::alarm : (silent_mode ? Phase::off : Phase::crash);
        since = now;
        return is_thermal ? Do::alarm : (silent_mode ? Do::nothing : Do::crash);
    }

    constexpr Do step(uint32_t now) {
        if (phase == Phase::crash && now - since >= crash_ms) {
            phase = Phase::off;
        }
        if (phase == Phase::alarm && now - since >= alarm_ms) {
            phase = Phase::reminders;
            since = now;
            return Do::alarm_stop;
        }
        if (phase == Phase::reminders && now - since >= reminder_ms) {
            since = now;
            return Do::reminder;
        }
        return Do::nothing;
    }

    /// Molette : plus rien, rappels compris
    constexpr void mute() {
        phase = Phase::off;
    }

    /// L'alarme ou ses rappels : c'est à la molette de les couper
    constexpr bool on() const {
        return phase != Phase::off;
    }

private:
    enum class Phase : uint8_t {
        off,
        crash,
        alarm,
        reminders,
    };
    Phase phase = Phase::off;
    uint32_t since = 0;
};

} // namespace od3d::crash
