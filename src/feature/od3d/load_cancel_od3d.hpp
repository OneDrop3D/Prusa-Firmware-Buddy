/// @file
/// OneDrop3D (T95, retour du 08/12) : « Annuler » pendant un chargement par le MMU, dès la première seconde.
///
/// Le MMU ne sait pas arrêter une commande en cours : il refuse toute autre commande tant que la précédente n'est pas
/// finie (Prusa-Firmware-MMU, Application::PlanCommand). Seul un redémarrage l'interromprait, moteurs coupés net : on
/// l'évite. L'annulation se fait donc aux étapes sûres, le MMU laissé au repos (filament à la poulie ou derrière le
/// FINDA, sélecteur libre) :
/// - chauffe de la buse (chargement M701, déchargement M702) : arrêt aussitôt, rien n'a bougé ;
/// - préchargement (M704) : le MMU arrête lui-même son avance sans limite vers le FINDA à l'appui d'un de ses boutons
///   (MMU-116), recule le filament et libère le sélecteur ; l'imprimante envoie cet appui (PreloadStop) ;
/// - chargement jusqu'à la buse (M701) : le MMU finit le T en cours, puis le filament revient à la poulie, comme la
///   reprise de Prusa après un chargement manqué (MMU2::ToolChangeCommonOnce) ; arrivé dans la buse, il est déchargé
///   avec sa pointe façonnée, comme un déchargement normal.
/// « Précharger tout » : les emplacements qui restent ne bougent pas.
///
/// Erreur du MMU (19/12, filament bloqué au préchargement : « Réessayer » seulement, puis la même erreur sans fin, imprimante
/// éteinte) : hors impression, son écran propose aussi « Annuler » (give_up). Le MMU redémarre, seul moyen de quitter son
/// erreur, et l'opération s'arrête là : sa commande interrompue n'est pas relancée. MMU muet (câble, carte) : Prusa n'ouvre
/// aucun écran et attend sans fin ; « Annuler » du bandeau abandonne de même (audit du 22/12, n° 24).
///
/// L'interface demande (request) ; la tâche Marlin décide, aux étapes sûres (requested). Jamais pendant une impression.
#pragma once

#include <atomic>
#include <cstdint>
#include <utility>

namespace od3d::load_cancel {

/// Préchargement annulé : quand appuyer sur un bouton du MMU. Seulement pendant la première avance vers le FINDA, la
/// seule qui écoute les boutons (sans limite, elle attend le filament) : la deuxième, de contrôle, et le recul ne les
/// lisent pas, et un appui gardé jusqu'à la fin ferait bouger le sélecteur (manœuvre à la main du MMU au repos). De
/// nouveau toutes les 500 ms : un appui reçu pendant que le galet se serre est effacé.
class PreloadStop {
public:
    enum class Feed : uint8_t {
        idle, ///< pas de commande (avant le début)
        to_finda, ///< avance vers le FINDA
        other, ///< recul, contrôle, galet qui se libère, erreur…
    };
    static constexpr uint32_t repeat_ms = 500;

    /// Erreur du MMU (répété tant qu'elle dure). « Réessayer » repart par une avance sans limite, qui écoute les boutons comme
    /// la première ; filament resté au FINDA : il recule d'abord, et l'avance d'après, de contrôle, ne les lit pas
    constexpr void error() {
        fed = past = pressed = false;
        after_error = true;
    }

    /// À chaque état lu du MMU, opération annulée ou non ; vrai : appuyer maintenant
    constexpr bool press(Feed feed, bool cancel, uint32_t now_ms) {
        if (feed == Feed::to_finda) {
            fed = true;
        } else if (fed || (after_error && feed == Feed::other)) {
            past = true; // la première avance est finie : plus jamais d'appui pour ce préchargement
        }
        if (past || feed != Feed::to_finda || !cancel || (pressed && now_ms - pressed_ms < repeat_ms)) {
            return false;
        }
        pressed = true;
        pressed_ms = now_ms;
        return true;
    }

private:
    bool fed = false;
    bool past = false;
    bool pressed = false;
    bool after_error = false; ///< « Réessayer » pas encore suivi d'un mouvement
    uint32_t pressed_ms = 0;
};

/// Ce que « Annuler » peut faire de l'opération en cours
enum class Kind : uint8_t {
    load, ///< chargement, déchargement : aux étapes sûres
    preload, ///< aussi par un appui sur un bouton du MMU
    error_only, ///< éjection, coupe, mesure du MMU : seulement depuis l'écran d'une erreur
};

/// État partagé entre l'interface et la tâche Marlin
class State {
public:
    // ---- Interface ----

    /// Série de count opérations envoyées d'un coup (« Précharger tout »), avant de les envoyer ; 0 : aucune
    void series(uint8_t count) {
        if (!active) {
            cancel = false; // une annulation d'avant ne vaut pas pour la nouvelle série ; celle en cours la garde
        }
        left = count;
    }

    /// « Annuler » : l'opération en cours, et ce qui reste de la série ; faux s'il n'y a rien à annuler
    bool request() {
        if (!active && !left) {
            return false;
        }
        cancel = true;
        return true;
    }

    /// Une opération que « Annuler » peut arrêter à ses étapes est en cours
    bool available() const { return active && kind != Kind::error_only; }

    /// L'écran d'une erreur du MMU peut proposer « Annuler »
    bool can_give_up() const { return active; }

    /// La dernière opération commencée est un préchargement qui est allé au bout : ni en cours, ni annulé, ni abandonné
    /// (MMU-5 : l'assistant « Nouvelle bobine » n'avance que là)
    bool preloaded() const { return preload_done; }

    /// « Annuler » a été demandé pour l'opération en cours (« Annulation… » à l'écran)
    bool cancelling() const { return cancel && (active || left); }

    /// Opérations de la série pas encore commencées (MMU-6 : l'emplacement en cours de « Précharger tout »)
    uint8_t left_in_series() const { return left; }

    // ---- Tâche Marlin ----

    /// Début d'une opération que l'utilisateur peut annuler (allowed : hors impression, MMU actif). Faux : elle fait
    /// partie d'une série déjà annulée, ne pas la lancer.
    bool begin(bool allowed, Kind k) {
        const uint8_t l = left;
        if (l) {
            left = uint8_t(l - 1);
            if (cancel) {
                if (l == 1) {
                    cancel = false; // fin de la série annulée
                }
                return false;
            }
        }
        cancel = false;
        preload_done = false;
        kind = begun = k;
        gave_up = false;
        stop = {};
        active = allowed;
        return true;
    }

    /// Le MMU va pousser le filament ; aussi une 2e fois, après « Réessayer » à la question de la couleur
    void loading() { kind = begun; }

    /// Le filament est dans la buse : plus rien à annuler, seulement l'abandon depuis une erreur (audit du 22/12, n° 26)
    void loaded() {
        kind = Kind::error_only;
        cancel = false; // demandé trop tard : « Annulation... » restait écrit jusqu'à la fin, filament chargé quand même
    }

    /// Fin de l'opération
    void end() { active = false; }

    /// Préchargement fini sans erreur ; pas s'il a été annulé : le MMU finit aussi sa commande, filament reculé
    void preload_finished() { preload_done = !cancel; }

    /// L'utilisateur a demandé l'annulation de l'opération en cours
    bool requested() const { return active && cancel; }

    /// « Annuler » depuis une erreur du MMU : plus aucune commande du MMU jusqu'à la fin de l'opération
    void give_up() {
        if (active) {
            cancel = gave_up = reset_due = true;
        }
    }

    /// Le MMU est à redémarrer après un abandon (une fois) ; reset_left : l'opération est finie, il ne l'a pas été
    bool take_reset() { return std::exchange(reset_due, false); }
    bool reset_left() { return !active && take_reset(); }
    bool given_up() const { return active && gave_up; }

    /// Le MMU signale une erreur (répété tant qu'elle dure). Vrai : préchargement déjà annulé, ne pas réessayer
    bool mmu_error() {
        stop.error();
        return requested() && kind == Kind::preload;
    }

    /// Préchargement en cours, annulé : appuyer maintenant sur un bouton du MMU ? (à chaque état lu du MMU)
    bool preload_press(PreloadStop::Feed feed, uint32_t now_ms) {
        return active && kind == Kind::preload && stop.press(feed, cancel, now_ms);
    }

private:
    std::atomic<bool> active { false };
    std::atomic<bool> cancel { false };
    std::atomic<uint8_t> left { 0 };
    std::atomic<Kind> kind { Kind::load };
    std::atomic<bool> preload_done { false };
    // Tâche Marlin seulement
    Kind begun = Kind::load; ///< celle de begin(), loaded() en change
    bool gave_up = false;
    bool reset_due = false;
    PreloadStop stop;
};

inline State instance;

/// La durée d'une opération que l'on peut annuler (tâche Marlin)
class Scope {
public:
    explicit Scope(bool allowed, Kind kind = Kind::load)
        : run(instance.begin(allowed, kind)) {}
    ~Scope() { instance.end(); }
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

    /// Faux : opération d'une série annulée, à sauter
    bool runs() const { return run; }

private:
    const bool run;
};

inline bool requested() { return instance.requested(); }
inline bool given_up() { return instance.given_up(); }

} // namespace od3d::load_cancel
