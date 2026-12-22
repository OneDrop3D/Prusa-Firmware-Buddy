/// @file
/// OneDrop3D : ce que l'en-tête dit à la place de son titre (show_notice, widgets_od3d.hpp). Partie pure, testée seule
/// (tests/unit/feature/od3d/notice_test.cpp). La règle (audit du 22/12, n° 57, 60, 143, 144 et 149) :
/// - une alerte (bobine presque vide, choc, fin d'impression) n'est dite qu'une fois : elle reste 8 s à l'écran, comptées
///   seulement quand on peut la voir. Un bandeau d'état, une raison déjà là, un titre trop étroit ou l'écran éteint la
///   retardent. La suivante la remplace ; la fin d'une impression s'oublie quand une autre part ;
/// - une raison (pourquoi un bouton est éteint) répond à un toucher : tout de suite ou jamais, plus tard elle serait fausse.
///   Elle ne remplace jamais une alerte à l'écran. Elle passe par-dessus un bandeau d'échec ou de question ; celui d'une étape
///   en cours la jette (il dit déjà ce qui occupe l'imprimante), sauf quand la feuille de l'opération est ouverte et le répète.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace od3d {

class Notices {
public:
    using Text = std::array<char, 48>; ///< deux lignes séparées par '\n' ; vide : rien
    static constexpr uint32_t show_ms = 8000;
    static constexpr uint32_t turn_ms = 250; ///< compté au plus d'un tour de l'en-tête au suivant (100 ms) ; plus long : il n'était pas à l'écran
    static constexpr uint32_t gone_ms = 1000; ///< sans être montré pendant ce temps (plus que le plus long dessin), un message n'est plus à l'écran

    enum class Band : uint8_t {
        none,
        busy, ///< une étape en cours
        busy_sheet, ///< une étape en cours, sa feuille ouverte
        waiting, ///< une question ou un échec
    };

    /// L'en-tête visible, à chaque tour
    struct Now {
        uint32_t ms;
        Band band = Band::none;
        bool lit = true; ///< écran allumé
        bool printing = false; ///< une impression tourne, pas encore finie
    };

    /// La place où écrire le texte ; nullptr : une raison, et une alerte est à l'écran. print_end : la fin d'une impression
    constexpr Text *say(uint32_t now_ms, bool is_reason, bool print_end = false) {
        if (is_reason && has_alert() && now_ms - alert.seen_ms < gone_ms) {
            return nullptr;
        }
        Notice &n = is_reason ? reason : alert;
        n.shown_ms = 0;
        n.seen_ms = now_ms;
        alert_ends_print = is_reason ? alert_ends_print : print_end;
        return &n.text;
    }

    /// Ce que l'en-tête montre, nullptr : son titre ou son bandeau. fits(texte) : il tient en entier à la place du titre
    template <class Fits>
    constexpr const Text *step(const Now &now, Fits fits) {
        if (now.band == Band::busy || !fits(reason.text) || now.ms - reason.seen_ms > gone_ms) {
            reason.text[0] = '\0';
        }
        if (alert_ends_print && now.printing) {
            alert.text[0] = '\0';
        }
        const bool answers = reason.text[0];
        if (!answers && !(has_alert() && now.band == Band::none && fits(alert.text))) {
            return nullptr;
        }
        Notice &n = answers ? reason : alert;
        if (answers || now.lit) {
            n.shown_ms += std::min(now.ms - n.seen_ms, turn_ms);
        }
        n.seen_ms = now.ms;
        if (n.shown_ms >= show_ms) {
            n.text[0] = '\0';
            return nullptr;
        }
        return &n.text;
    }

    /// Une alerte est à l'écran, ou attend de l'être
    constexpr bool has_alert() const { return alert.text[0]; }

private:
    struct Notice {
        Text text {};
        uint32_t shown_ms = 0; ///< temps passé à l'écran
        uint32_t seen_ms = 0; ///< dernier tour où elle y était ; d'abord, quand elle a été dite
    };
    Notice alert, reason;
    bool alert_ends_print = false;
};

} // namespace od3d
