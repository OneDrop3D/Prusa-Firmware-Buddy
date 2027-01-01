/// @file
/// OneDrop3D (interface G) : ce qu'est un contact sur l'écran tactile (toucher, défilement, balayage), d'après le
/// déplacement du doigt entre sa pose et son lever et la durée du contact. Fonction pure, testée seule.
#pragma once

#include <cstdint>
#include <window_event.hpp>

namespace od3d::gesture {

/// Toucher : le doigt a bougé de 9 px au plus sur chaque axe, partout (T169a, retour du 13/12 : « je n'arrive pas à
/// cliquer sur les blocs » ; H17-1 : jusqu'au défilement, sans trou entre les deux). Chez Prusa : 0 px, 3 px dans les
/// seuls claviers de saisie (LenientClickGuard)
inline constexpr int16_t click_max = 9;
/// Défilement vertical d'une liste : comme Prusa, dès 10 px et surtout vertical
inline constexpr int16_t scroll_min = 10;
/// Balayage horizontal (retour) : au moins 60 px, surtout horizontal, en moins de 600 ms. Un toucher un peu glissé, un
/// défilement de travers ou un curseur tiré lentement n'en sont jamais un (chez Prusa : 10 px, sans durée).
inline constexpr int16_t swipe_min = 60;
inline constexpr uint32_t swipe_max_ms = 600;
/// Double toucher : le second tombe sur l'écran que le premier vient d'ouvrir ou de découvrir. Ce qui bouge, chauffe ou engage
/// n'écoute pas pendant ce temps
inline constexpr int32_t double_tap_ms = 400;

/// dx, dy : du point de pose au dernier point touché ; ms : durée du contact. Rend TOUCH_CLICK, TOUCH_SWIPE_*, ou
/// GUI_event_t::_count si ce n'est rien.
constexpr GUI_event_t classify(int16_t dx, int16_t dy, uint32_t ms) {
    const int ax = dx < 0 ? -dx : dx;
    const int ay = dy < 0 ? -dy : dy;
    if (ax <= click_max && ay <= click_max) {
        return GUI_event_t::TOUCH_CLICK;
    }
    // « Surtout » : l'autre axe fait au plus la moitié (angle de 26,6° au plus, comme Prusa)
    if (ay >= scroll_min && 2 * ax <= ay) {
        return dy < 0 ? GUI_event_t::TOUCH_SWIPE_UP : GUI_event_t::TOUCH_SWIPE_DOWN;
    }
    if (ax >= swipe_min && 2 * ay <= ax && ms < swipe_max_ms) {
        return dx < 0 ? GUI_event_t::TOUCH_SWIPE_LEFT : GUI_event_t::TOUCH_SWIPE_RIGHT;
    }
    return GUI_event_t::_count;
}

/// Relecture du 13/12 (T169b) : un toucher posé pendant le dessin d'un nouvel écran ou d'un dialogue visait ce qui était
/// à l'écran avant. Remis au nouveau à la fin du dessin, un double appui à l'aveugle pouvait valider « Êtes-vous sûr ? ».
/// Il est jeté si ce qui reçoit les touchers a changé entre la pose du doigt et la distribution du geste. Fil de
/// l'interface seulement (écrans, dialogues, dessin et lecture du tactile y sont tous)
class ScreenEpoch {
public:
    /// Un écran ou un dialogue s'ouvre ou se ferme : ce qui recevra les touchers change
    void changed() { ++current_; }
    /// Fin d'un dessin : l'écran montre ce qui reçoit les touchers
    void drawn() { shown_ = current_; }
    /// À la pose du doigt : ce que l'utilisateur voyait (pendant un dessin, ce que montrait le dessin d'avant)
    uint32_t at_touch_down() const { return shown_; }
    /// À la distribution : faux si l'écran a changé depuis la pose
    bool still(uint32_t posed) const { return posed == current_; }

private:
    uint32_t current_ = 0;
    uint32_t shown_ = 0;
};
inline ScreenEpoch screen_epoch;

/// Feuille tirée vers le bas par sa poignée ou son haut (retour du 22/11 : « prendre la petite tige et la baisser pour fermer le
/// menu » ; toutes les feuilles depuis le 01/01)
namespace pull {

    /// Le doigt saisit la fiche dès 10 px vers le bas, surtout vertical ; avant, c'est encore un toucher ou un balayage
    inline constexpr int16_t grab_min = 10;
    static_assert(click_max < grab_min, "un toucher ne saisit jamais la fiche");
    constexpr bool grabs(int16_t dx, int16_t dy) {
        return dy >= grab_min && dy > (dx < 0 ? -dx : dx);
    }

    /// Décalage de la fiche sous un doigt descendu de dy : jamais au-dessus de sa place, au plus max
    constexpr int16_t offset(int16_t dy, int16_t max) {
        return dy < 0 ? 0 : (dy > max ? max : dy);
    }

    /// Lâchée : fermée à partir du tiers de sa hauteur, sinon elle remonte
    constexpr bool closes(int16_t offset, int16_t height) {
        return 3 * offset >= height;
    }
    /// Un coup bref vers le bas ferme aussi, même court
    inline constexpr uint32_t flick_ms = 250;

    /// Une image toutes les 40 ms au plus (25 images/s)
    inline constexpr uint32_t frame_ms = 40;
    /// Remontée : le décalage de l'image suivante (÷ 3, 4 images depuis le tiers de la fiche : 160 ms)
    constexpr int16_t spring(int16_t offset) {
        return offset / 3;
    }

} // namespace pull

} // namespace od3d::gesture
