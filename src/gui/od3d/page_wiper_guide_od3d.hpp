/// @file
/// OneDrop3D (27/12) : « Place de l'essuyeur », pas à pas (écran : screen_wiper_guide_od3d.hpp). À gauche la croix et le plateau
/// de « Déplacer les axes », rien d'autre à ouvrir ; à droite ce qu'il faut faire et le coin à atteindre ; au pied, à la main,
/// revenir, enregistrer.
#pragma once

#include "page_move_od3d.hpp"

#include <feature/od3d/wiper_guide_od3d.hpp>

namespace od3d {

struct WiperGuideModel {
    enum Tag : uint8_t {
        tag_x_minus, ///< jusqu'à tag_z_minus : une touche de MoveModel, le pas à la place de l'origine
        tag_step = MoveModel::tag_origin,
        tag_z_minus = MoveModel::tag_z_minus,
        tag_next, ///< enregistrer, commencer, essayer
        tag_hand, ///< pousser la tête à la main ; à la fin, « Terminé »
        tag_back,
        tag_count,
    };
    static constexpr uint8_t keys = tag_z_minus + 1; ///< les touches qui bougent la tête, et le pas

    ui::Chrome chrome = ui::no_chrome;
    wiper_guide::Step step = wiper_guide::Step::intro;
    bool jog = false; ///< la croix sert : la tête est tenue et connue
    bool busy = false; ///< l'imprimante bouge ou mesure
    bool warning = false; ///< text dit ce qui ne va pas
    bool hand = false; ///< second bouton du pied montré, et retour possible (back)
    bool back = false;
    uint8_t jog_step = 1; ///< 0,1, 1 ou 10 mm
    uint8_t spin = 0;
    std::array<char, 40> title {}; ///< « Coin 2 sur 4 »
    ui::Text text {}, next {}, second {};
    std::array<char, 24> value {}; ///< « Profondeur : 0,4 mm », « X185.0 Y-12.0 »
    std::array<char, 12> z_text {};
};

namespace wiper_guide_page {
    inline constexpr Rect16 z_column = move::column(0);
    inline constexpr Rect16 panel = layout::after(move::columns, z_column.Width());
    /// Sans la croix, le texte prend toute la largeur
    constexpr Rect16 text_panel(bool jog) { return jog ? panel : move::body; }
    constexpr Rect16 button(uint8_t i) { return layout::column(layout::footer, 3, i); }

    constexpr Rect16 key(uint8_t tag) {
        using M = WiperGuideModel;
        return tag < M::keys ? move::key(tag) : button(tag - M::tag_next);
    }
} // namespace wiper_guide_page

void draw_wiper_guide(ui::Canvas &c, const WiperGuideModel &m);

} // namespace od3d
