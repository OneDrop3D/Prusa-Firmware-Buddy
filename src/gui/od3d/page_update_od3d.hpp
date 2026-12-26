/// @file
/// OneDrop3D (essai du 26/12) : « Mise à jour » (Réglages › Système), en page, comme « Modèle » : la version dans son anneau
/// et l'action à gauche, les étapes et les deux réglages à droite. L'écran (screen_update_od3d.hpp) remplit le modèle.
#pragma once

#include "layout_od3d.hpp"
#include "page_printer_model_od3d.hpp" // la même carte à gauche
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>

namespace od3d {

struct UpdateModel {
    /// Dans l'ordre de la molette
    enum Tag : uint8_t { tag_action,
        tag_automatic,
        tag_beta,
        tag_count };
    enum class Action : uint8_t { check,
        install,
        cancel };

    ui::Chrome chrome {}; ///< chrome.focus : la cible éclairée (Tag)
    std::array<char, 16> version {}; ///< dans l'anneau : la version trouvée, sinon celle de l'imprimante
    std::array<char, 80> state {}; ///< où en est la recherche, trois lignes au plus
    int8_t percent = 0; ///< l'anneau : 0 à 100 ; -1 : il tourne
    uint16_t turned = 0; ///< où il en est quand il tourne [degrés]
    style::Tone tone = style::Tone::accent; ///< de l'anneau
    std::array<ui::StepSpec::Mark, 3> steps {}; ///< chercher, télécharger, installer
    Action action = Action::check;
    bool can_act = true;
    bool automatic = false, beta = false;
};

namespace update_page {
    inline constexpr Rect16 card = printer_model_page::card, right = printer_model_page::right, action = printer_model_page::apply;
    inline constexpr Rect16 inner = layout::above(layout::inset(card, style::pad), style::h_button, style::pad_s);
    inline constexpr uint8_t state_lines = 3;
    inline constexpr Rect16 state = layout::bottom(inner, int16_t(state_lines *style::line_h(style::font_body)));
    inline constexpr Rect16 ring = layout::above(inner, state.Height(), style::pad_s);
    /// Les étapes en haut, les deux réglages dessous
    inline constexpr Rect16 rows = layout::bottom(right, 2 * style::h_row);
    inline constexpr Rect16 progress = layout::above(right, rows.Height());
    constexpr Rect16 row(uint8_t i) {
        return layout::row(rows, 2, i, 0);
    }
} // namespace update_page

void draw_update(ui::Canvas &c, const UpdateModel &m);

} // namespace od3d
