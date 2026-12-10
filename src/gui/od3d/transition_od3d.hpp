/// @file
/// OneDrop3D (T110, plan « affichage » du 10/12) : changement de page « éclair ». Quand un écran en remplace un autre,
/// le rétroéclairage s'éteint juste avant son premier dessin complet et se rallume dès la fin : on ne voit plus la page
/// arriver par morceaux. L'extinction et le rallumage sont dans le même bloc (Scope, dans Screens::Draw) : l'écran ne
/// peut pas rester noir. Le pilote de l'écran vérifie le plafond (cap_ms) entre deux fenêtres (tick). Jamais de noir
/// pour un redessin partiel, un dialogue, le premier écran après un démarrage (écrans rouge et bleu compris), la veille.
/// En-tête léger : inclus par le pilote de l'écran (ili9488.cpp) et par led_manager.cpp. Partie pure testée seule.
#pragma once

#include <cstdint>

namespace od3d::transition {

/// Valeur enregistrée (od3d_store().od3d_transition) ; toute autre valeur vaut « Directe »
enum class Mode : uint8_t {
    flash = 0,
    direct = 1,
};

/// Noir le plus long : au-delà l'écran se rallume, la fin du dessin se voit
inline constexpr uint32_t cap_ms = 600;

/// Ce dessin se fait-il écran éteint ? armed : un écran vient d'en remplacer un autre ; whole : l'écran courant est
/// entièrement à repeindre ; asleep : la veille tient déjà l'écran éteint
constexpr bool wants_dark(Mode mode, bool armed, bool whole, bool asleep) {
    return mode == Mode::flash && armed && whole && !asleep;
}

/// Le plafond est dépassé (les tics reviennent à zéro tous les 49 jours : soustraction non signée)
constexpr bool over_cap(uint32_t now_ms, uint32_t since_ms) {
    return now_ms - since_ms >= cap_ms;
}

void arm(); ///< Screens::InnerLoop : un écran en remplace un autre
bool dark(); ///< LEDManager : rétroéclairage à zéro tant que c'est vrai
extern bool is_dark; ///< pour tick() seulement
void check_cap();

/// ili9488_cmd_caset : entre deux fenêtres, aucun envoi en vol
inline void tick() {
    if (is_dark) [[unlikely]] {
        check_cap();
    }
}

/// Le temps du dessin dans Screens::Draw : éteint à la construction si wants_dark, rallume à la destruction
class Scope {
public:
    explicit Scope(bool whole);
    ~Scope();
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;
};

} // namespace od3d::transition
