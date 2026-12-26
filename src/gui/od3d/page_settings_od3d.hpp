/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.6, fiche T102) : l'onglet Réglages en page. Douze blocs (tuile
/// d'icône, titre court, valeur d'état) dans une grille de 3 × 4 qui ne défile pas. L'écran (ScreenSettings,
/// screen_settings_od3d.hpp) remplit le modèle à sa construction et pose une cible (ui::Zone) sur chaque bloc ;
/// l'en-tête et les onglets sont ses fenêtres (la page peint style::page_area).
#pragma once

#include "layout_od3d.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>
#include <img_resources.hpp>

namespace od3d {

struct SettingsModel {
    static constexpr uint8_t max_blocks = 12; ///< 3 × 4 : la grille ne défile pas

    struct Block {
        const img::Resource *icon = nullptr;
        const Color *tile = &style::tile; ///< le jeton de la teinte, lu au dessin (le thème change la palette)
        ui::Text title {}, state {};
        style::Tone tone = style::Tone::neutral; ///< warning : des calibrations à faire
        bool enabled = true; ///< Matériel et Système : éteints pendant une impression (UI-32, revue)
    };

    ui::Chrome chrome = ui::no_chrome; ///< chrome.focus : le bloc ciblé (son numéro)
    std::array<Block, max_blocks> blocks {};
    uint8_t count = 0; ///< blocs de cette imprimante (sans MMU : 11, les suivants remontent d'une case)
};

/// Les corps des blocs, rangée par rangée, calculés à la compilation : le dessin les demande à chaque bande
inline constexpr auto settings_blocks = [] {
    std::array<Rect16, SettingsModel::max_blocks> r;
    for (uint8_t i = 0; i < r.size(); ++i) {
        r[i] = layout::cell(style::page, 3, 4, i, style::gap_s);
    }
    return r;
}();

/// Corps du bloc i : le même pour le dessin et pour la cible
constexpr Rect16 settings_block(uint8_t i) {
    return settings_blocks[i];
}

/// Le contenu : le fond de la page et les blocs (l'en-tête et les onglets sont des fenêtres de l'écran)
void draw_settings(ui::Canvas &c, const SettingsModel &m);

} // namespace od3d
