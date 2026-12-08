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
/// L'interface demande (request) ; la tâche Marlin décide, aux étapes sûres (requested). Jamais pendant une impression.
#pragma once

#include <atomic>
#include <cstdint>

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

    /// À chaque état lu du MMU, opération annulée ou non ; vrai : appuyer maintenant
    constexpr bool press(Feed feed, bool cancel, uint32_t now_ms) {
        if (feed == Feed::to_finda) {
            fed = true;
        } else if (fed) {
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
    uint32_t pressed_ms = 0;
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

    /// Une opération que « Annuler » peut arrêter est en cours
    bool available() const { return active; }

    /// « Annuler » a été demandé pour l'opération en cours (« Annulation… » à l'écran)
    bool cancelling() const { return cancel && (active || left); }

    // ---- Tâche Marlin ----

    /// Début d'une opération que l'utilisateur peut annuler (allowed : hors impression, MMU actif). Faux : elle fait
    /// partie d'une série déjà annulée, ne pas la lancer.
    bool begin(bool allowed, bool preload) {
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
        preloading = preload;
        stop = {};
        active = allowed;
        return true;
    }

    /// Fin de l'opération
    void end() { active = false; }

    /// L'utilisateur a demandé l'annulation de l'opération en cours
    bool requested() const { return active && cancel; }

    /// Préchargement en cours, annulé : appuyer maintenant sur un bouton du MMU ? (à chaque état lu du MMU)
    bool preload_press(PreloadStop::Feed feed, uint32_t now_ms) {
        return active && preloading && stop.press(feed, cancel, now_ms);
    }

private:
    std::atomic<bool> active { false };
    std::atomic<bool> cancel { false };
    std::atomic<uint8_t> left { 0 };
    // Tâche Marlin seulement
    bool preloading = false;
    PreloadStop stop;
};

inline State instance;

/// La durée d'une opération que l'on peut annuler (tâche Marlin)
class Scope {
public:
    Scope(bool allowed, bool preload = false)
        : run(instance.begin(allowed, preload)) {}
    ~Scope() { instance.end(); }
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

    /// Faux : opération d'une série annulée, à sauter
    bool runs() const { return run; }

private:
    const bool run;
};

inline bool requested() { return instance.requested(); }

} // namespace od3d::load_cancel
