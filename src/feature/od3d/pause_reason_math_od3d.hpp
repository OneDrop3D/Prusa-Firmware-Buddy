/// @file
/// OneDrop3D (17/12) : pourquoi l'impression est en pause, partie pure (tests/unit/feature/od3d/pause_reason_test.cpp).
/// Retour du 17/12 : « s'est mise en pause toute seule, pas de message ». Chez Prusa, une pause demandée à distance, par
/// le fichier ou par notre sécurité collision ne laisse aucune trace à l'écran. Lecture seule : rien ici ne met en pause,
/// ni ne fait repartir.
#pragma once

#include <cstdint>
#include <utility>

namespace od3d::pause_reason {

/// L'ordre est celui de la colonne « reason » de OD3D_PAUS.CSV (names, pause_reason_od3d.cpp)
enum class Reason : uint8_t {
    none,
    button, ///< l'écran de l'imprimante : pas de raison affichée, notée dans le journal (appui involontaire)
    file, ///< M601 ou M25 (un ordinateur branché peut aussi l'envoyer : la file de Marlin ne le distingue pas)
    remote, ///< Connect, PrusaLink
    usb, ///< lecture de la clé
    damaged, ///< fichier abîmé
    not_downloaded, ///< fichier pas encore reçu en entier
    collision, ///< F38
    fan,
    temperature,
    crash, ///< chocs répétés ou axe trop court, « Pause » choisi sur l'écran de Prusa
    power, ///< coupure pendant une pause
    not_resumed, ///< reprise abandonnée (consigne de buse changée pendant la réchauffe, ventilateur)
    mmu_silent, ///< pas une pause de Prusa : impression arrêtée sur un changement de bobine, le MMU ne répond plus
    unknown,
    _count,
};

/// L'état de Prusa (marlin_server::State), vu d'ici
enum class Stage : uint8_t {
    off, ///< pas d'impression, arrêt, fin
    running,
    paused, ///< mise en pause, pause, et nouvel essai de lecture pendant la pause
    resuming,
    recovering, ///< reprise après un choc ou une interruption (fin de bobine) : passe par « Pause » sans s'y arrêter
    crash_choice, ///< écran de Prusa après des chocs répétés : il attend une réponse
    power,
};

/// Ce qui se voit au moment où la pause commence
struct Causes {
    bool collision = false;
    bool command = false; ///< M601 ou M25 vient de passer
    bool button = false, remote = false; ///< demande reçue par marlin_client
    Reason media = Reason::none; ///< alerte de Prusa : usb, damaged, not_downloaded
    Reason fault = Reason::none; ///< alerte de Prusa : fan, temperature (peut dater d'avant la pause)
};

/// Prusa réessaie seul et repart seul quand la lecture revient : la clé ne sert pas à écrire en attendant
constexpr bool is_media(Reason r) {
    return r == Reason::usb || r == Reason::damaged || r == Reason::not_downloaded;
}

constexpr Reason cause_of(const Causes &c) {
    return c.collision           ? Reason::collision
        : c.command              ? Reason::file
        : c.media != Reason::none ? c.media
        : c.button               ? Reason::button
        : c.remote               ? Reason::remote
        : c.fault != Reason::none ? c.fault
                                 : Reason::unknown;
}

class Tracker {
public:
    static constexpr uint32_t mmu_silent_ms = 3000; ///< une coupure plus courte se rattrape sans que rien ne s'arrête

    /// À chaque tour de Marlin. causes : appelée seulement quand une pause commence.
    /// @return une raison vient d'apparaître : une ligne pour le journal
    template <class F>
    constexpr bool step(Stage now, bool mmu_silent, uint32_t now_ms, F &&causes) {
        const Stage was = std::exchange(stage, now);
        if (!(now == Stage::running && mmu_silent)) {
            silent_since = now_ms;
        }
        if (now == Stage::paused) {
            return was != Stage::paused && set(reason_after(was, causes));
        }
        return set(now_ms - silent_since >= mmu_silent_ms ? Reason::mmu_silent : Reason::none);
    }

    constexpr Reason reason() const { return current; }

private:
    template <class F>
    static constexpr Reason reason_after(Stage was, F &causes) {
        switch (was) {
        case Stage::recovering:
            return Reason::none; // « Pause » le temps de relancer l'impression
        case Stage::crash_choice:
            return Reason::crash;
        case Stage::power:
            return Reason::power;
        case Stage::resuming: {
            const Causes c = causes();
            return c.media != Reason::none ? c.media : c.fault != Reason::none ? c.fault : Reason::not_resumed;
        }
        default:
            return cause_of(causes());
        }
    }

    constexpr bool set(Reason r) {
        return std::exchange(current, r) != r && r != Reason::none;
    }

    Stage stage = Stage::off;
    Reason current = Reason::none;
    uint32_t silent_since = 0;
};

} // namespace od3d::pause_reason
