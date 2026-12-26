/// @file
/// La fenêtre qui avait la molette avant une feuille, pour la lui rendre.
///
/// Les dialogues de Prusa prennent les touches sans prendre la molette ; nos feuilles la prennent. À leur fermeture, nos pages
/// et les listes la remettent elles-mêmes (InitState) ; un écran de Prusa sans état (départ d'une impression, impression par
/// câble) n'avait plus aucune cible : la molette ne faisait rien, et window_frame_t ignore alors aussi le doigt (26/12).
#pragma once

#include <window.hpp>

namespace od3d {

class KeptFocus {
public:
    KeptFocus()
        : window(window_t::GetFocusedWindow())
        , below(top) {
        top = this;
    }
    ~KeptFocus() {
        KeptFocus **p = &top; // pas toujours la dernière : une feuille peut se fermer sous une autre
        while (*p && *p != this) {
            p = &(*p)->below;
        }
        *p = *p ? below : nullptr;
    }
    KeptFocus(const KeptFocus &) = delete;

    /// closed disparaît (~window_t) : plus personne ne la lui rendra
    static void forget(const window_t *closed) {
        for (KeptFocus *k = top; k; k = k->below) {
            if (k->window == closed) {
                k->window = nullptr;
            }
        }
    }

    window_t *window; ///< nullptr : aucune, ou disparue depuis

private:
    KeptFocus *below;
    static inline KeptFocus *top = nullptr;
};

} // namespace od3d
