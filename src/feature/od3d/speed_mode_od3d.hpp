/// @file
/// OneDrop3D (retour du 26/11) : modes de vitesse, choisis pendant l'impression dans Paramètres › Vitesse ou depuis la
/// vitesse de l'écran d'impression (screen_printing_od3d.cpp), avec le réglage à la main (MI_SPEED, 10 à 300 %).
/// Un mode pose la vitesse (comme M220). Silencieux bride aussi le ventilateur de pièce (Temperature::manage_fans) et
/// le plafond de la régulation des ventilateurs de l'enceinte (XBuddyExtension::step) ; le ventilateur du radiateur de
/// la buse et les secours de surchauffe de l'enceinte ne changent pas. Le mode vaut pour l'impression en cours : le
/// bridage s'arrête à sa fin (finalize_print), et la vitesse revient à 100 % (MOUV-3 : déplacements à la main, USB).
/// T233 : au-delà de 100 %, l'accélération du fichier monte avec la vitesse (boosted_acceleration).
/// T234 : Soigné garde 100 %, mais trace la paroi visible plus lentement (feature_marks_od3d.hpp, Planner) et vérifie
/// l'origine X/Y toutes les 20 couches (origin_check_od3d.hpp).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <utility>

namespace od3d::speed_mode {

enum class Mode : uint8_t {
    quiet, ///< Silencieux
    careful, ///< Soigné
    normal,
    fast, ///< Rapide
    faster, ///< Très rapide
    fastest, ///< Ultra rapide
};

/// Vitesse de chaque mode [%], dans l'ordre de Mode (propositions de l'utilisateur ; Silencieux : 80)
inline constexpr std::array<uint16_t, 6> percents { 80, 100, 100, 130, 160, 250 };

constexpr uint16_t percent(Mode m) {
    return percents[std::to_underlying(m)];
}

inline constexpr uint8_t quiet_print_fan_pwm = 153; ///< ventilateur de pièce en Silencieux : 60 % au plus
inline constexpr uint8_t quiet_chamber_fans_pwm = 102; ///< régulation de l'enceinte en Silencieux : 40 % au plus

/// Silencieux choisi : ventilateurs bridés jusqu'à la fin de l'impression
inline std::atomic<bool> quiet = false;

/// Soigné choisi, jusqu'à la fin de l'impression ; écrit par le fil de Marlin (feature_marks::set_careful)
inline std::atomic<bool> careful = false;
/// Interface, juste avant marlin_client::set_print_speed : Soigné et Normal ont la même vitesse
inline std::atomic<bool> careful_request = false;

inline constexpr float careful_wall_mm_s = 150.f; ///< paroi visible en Soigné, au plus
inline constexpr float careful_wall_acceleration = 4000.f; ///< idem [mm/s²]

/// T233 : jamais au-delà des 10 000 mm/s² que Prusa donne à la CORE One ; un fichier qui demande plus garde sa valeur
inline constexpr float boost_ceiling = 10000.f;

/// Accélération d'un tracé du fichier à la vitesse choisie [%]
constexpr float boosted_acceleration(float file, int16_t speed_percent) {
    return speed_percent <= 100 ? file : std::max(file, std::min(file * speed_percent / 100.f, boost_ceiling));
}

/// Audit du 22/12 (n° 16) : durée à montrer à la vitesse speed_percent, d'après celle du fichier. Plus lent : allongée, comme
/// chez Prusa. Plus rapide : celle du fichier, un maximum que l'écran fait précéder de « ~ » ; l'accélération bride, T233
/// calcule 6 à 12 % de gain là où la division par la vitesse en annonçait 23 à 60 %
constexpr uint32_t shown_seconds(uint32_t file, uint32_t speed_percent) {
    return speed_percent == 0 || speed_percent >= 100 ? file : uint32_t(uint64_t(file) * 100 / speed_percent);
}

/// IMP-202 : un mode plus rapide que Normal choisi avant l'impression attend que la tête imprime à first_layer_z ou
/// plus haut : la purge et la première couche restent à 100 % (décollement, manque de matière). Fil de Marlin.
/// shortcut: une première couche de 0,4 mm ou plus (buse de 0,6 ou plus) prend le mode dès cette couche ; à revoir
/// si d'autres buses servent (IMP-104)
inline constexpr float first_layer_z = 0.4f;
inline int8_t waiting = -1; ///< mode en attente de la fin de la première couche ; -1 : aucun

/// Mode en cours d'après la vitesse ; rien : vitesse réglée à la main
inline std::optional<Mode> current(uint16_t speed_percent) {
    if (speed_percent == percent(Mode::normal)) {
        return careful ? Mode::careful : Mode::normal;
    }
    for (size_t i = 0; i < percents.size(); ++i) {
        if (percents[i] == speed_percent) {
            return Mode(i);
        }
    }
    return std::nullopt;
}

/// Mode à montrer : celui qui attend la 2e couche, sinon celui de la vitesse en cours (audit du 22/12, n° 71)
inline std::optional<Mode> shown(uint16_t speed_percent) {
    const int8_t w = waiting;
    return w >= 0 && size_t(w) < percents.size() ? std::optional(Mode(w)) : current(speed_percent);
}

/// Mode suivant, dans l'ordre de Mode (« Avant l'impression » : un toucher sur « Vitesse »), Ultra → Silencieux
constexpr Mode next(Mode m) {
    return Mode((std::to_underlying(m) + 1) % percents.size());
}

/// « Avant l'impression » (08/12, « on doit pouvoir changer les modes de vitesse ») : le mode choisi vaut pour la seule
/// impression demandée juste après, comme le choix « Maillage » (mesh_memory::PrintChoice) ; les autres départs
/// (PrusaLink, Connect, réimpression) gardent les 100 % de Prusa
inline std::atomic<int8_t> next_choice = -1;
inline int8_t print_choice = -1; ///< fil de Marlin

/// Interface, juste avant marlin_client::print_start
inline void choose_for_next_print(Mode m) {
    next_choice = int8_t(std::to_underlying(m));
}

/// Fil de Marlin, à chaque demande d'impression : elle prend le choix posé juste avant, ou aucun
inline void on_print_request() {
    print_choice = next_choice.exchange(-1);
}

/// Départ de l'impression, après la remise à 100 % de Prusa : le mode choisi pour elle, une seule fois
inline std::optional<Mode> take_print_choice() {
    const int8_t c = print_choice;
    print_choice = -1;
    return c < 0 || size_t(c) >= percents.size() ? std::nullopt : std::optional<Mode>(Mode(c));
}

/// SECU-3 : gardé par la coupure de courant (power_panic_storage.hpp) ; la vitesse elle-même l'est par Prusa
struct State {
    bool quiet;
    int8_t waiting; // sans valeur par défaut : state_buf reste à zéro au démarrage (.bss, .backup_ram)
    bool careful;
};
inline State save() {
    return { quiet, waiting, careful };
}
inline void restore(const State &state) {
    quiet = state.quiet;
    waiting = state.waiting;
    careful = state.careful;
}

/// Départ de l'impression avec le mode m : vitesse à poser tout de suite ; un mode rapide attend (waiting)
inline uint16_t start(Mode m) {
    const bool fast = percent(m) > 100;
    waiting = fast ? int8_t(std::to_underlying(m)) : -1;
    return fast ? 100 : percent(m);
}

/// Vitesse demandée à l'écran pendant l'impression [%], et combien de fois : M600, la prise d'origine et le palpage rendent à la
/// fin la vitesse d'avant eux ; une demande faite entre-temps est gardée (audit du 22/12, n° 14). Fil de Marlin
inline uint8_t asked_count = 0;
inline uint16_t asked_percent = 100;

/// La vitesse en cours, à rendre plus tard
class SavedSpeed {
public:
    constexpr SavedSpeed() = default;
    explicit SavedSpeed(int16_t now)
        : percent(now)
        , count(asked_count) {}
    int16_t restored() const { return count == asked_count ? percent : int16_t(asked_percent); }

private:
    int16_t percent = 100;
    uint8_t count = 0;
};

/// L'écran demande percent. Rend la vitesse à poser tout de suite : un mode rapide attend la 2e couche (start)
inline uint16_t ask(uint16_t percent, float max_printed_z) {
    waiting = -1;
    const auto mode = max_printed_z < first_layer_z ? current(percent) : std::nullopt;
    asked_percent = mode ? start(*mode) : percent;
    ++asked_count;
    return asked_percent;
}

/// À chaque tour du serveur : vitesse du mode en attente à poser maintenant, une seule fois (feedrate_percent : la
/// vitesse en cours ; max_printed_z : le plus haut point imprimé). Une vitesse changée entre-temps l'annule.
inline std::optional<uint16_t> step_waiting(int16_t feedrate_percent, float max_printed_z) {
    if (waiting < 0 || size_t(waiting) >= percents.size()) {
        return std::nullopt;
    }
    if (feedrate_percent != 100) {
        waiting = -1; // vitesse changée par un G-code : elle prime
        return std::nullopt;
    }
    if (max_printed_z < first_layer_z) {
        return std::nullopt;
    }
    const uint16_t p = percent(Mode(waiting));
    waiting = -1;
    return p;
}

/// PWM du ventilateur de pièce, bridée en Silencieux
constexpr uint8_t print_fan_pwm(uint8_t pwm, bool is_quiet) {
    return is_quiet ? std::min(pwm, quiet_print_fan_pwm) : pwm;
}

/// Plafond de la régulation automatique des ventilateurs de l'enceinte (celui des réglages), bridé en Silencieux
constexpr uint8_t chamber_fans_max_pwm(uint8_t max_pwm, bool is_quiet) {
    return is_quiet ? std::min(max_pwm, quiet_chamber_fans_pwm) : max_pwm;
}

} // namespace od3d::speed_mode
