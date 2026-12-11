/// @file
/// OneDrop3D (F1, interface G) : « Déplacer les axes » (SPEC_G.md §3.17), à la place de la liste de Prusa
/// (Contrôle > Déplacer axe). Croix XY avec l'origine XY au centre, colonnes Z et E, pas de 0.1 à 50 mm,
/// carte du plateau à toucher. Pas relatifs (G1, diagonales comprises) et carte (G123) aux vitesses du menu Prusa.
/// X et Y sans origine bougent quand même, comme la prise d'origine : arrêt au contact d'un bord (M1990). Z sans
/// origine propose la prise d'origine ; E reste bloqué tant que la buse est froide. « Axes du MMU » ouvre ses moteurs.
#pragma once

#include "page_move_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "widgets_od3d.hpp"

#include <utility>

namespace od3d {

/// Dessiné par sa page (page_move_od3d.hpp, T106) : une cible (ui::Zone) par touche, par pas et pour « Couper
/// moteurs » ; le plan du plateau n'est pas une cible (pas la molette, que la croix remplace) : l'écran lit son toucher
class ScreenMove final : public ui::PageScreen {
public:
    ScreenMove();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenMove(std::index_sequence<I...>);

    void update();
    /// Le réticule et le point de la tête là où il est : à recomposer
    void mark_head();

    // Ordre de construction = ordre de la molette (SPEC_G.md §3.17)
    Header header;
    MoveModel model;
    ui::Zone zones[MoveModel::tag_count];
    TabBar tabs;
};

} // namespace od3d
