/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.10, fiche T106) : le gabarit « trois panneaux » (doc/od3d/STYLE.md
/// §7) en page, pour les moteurs du MMU (poulie, sélecteur, galet) et la musique des moteurs (fichier, son, lecture).
/// Chaque panneau : un titre, une note calée à droite, une rangée de boutons de h_button_s en colonnes égales (3 ou 6) ;
/// une case peut couvrir plusieurs colonnes, ou n'être qu'un texte (le nom du fichier). Les écrans
/// (screen_mmu_od3d.hpp, screen_music_od3d.hpp) remplissent le modèle et posent une cible (ui::Zone) par bouton.
#pragma once

#include "layout_od3d.hpp"
#include "spool_draw.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>
#include <img_resources.hpp>

namespace od3d {

struct PanelsModel {
    static constexpr uint8_t count = 3;
    static constexpr uint8_t max_cells = 6;

    struct Cell {
        ui::Text label {};
        const img::Resource *icon = nullptr;
        spool::Look spool {}; ///< petite bobine à la place de l'icône (has_spool)
        bool has_spool = false;
        ui::Look look = ui::Look::raised; ///< selected : la position réelle ; danger : arrêter
        bool enabled = true;
        bool text = false; ///< un texte au milieu de sa case (le nom du fichier), pas un bouton
        bool muted = false; ///< text : estompé (« Aucun fichier .mid »)
        uint8_t first = 0, span = 1; ///< colonnes couvertes
        ui::Accessory accessory = ui::Accessory::none; ///< un réglage oui/non : l'interrupteur (ui::ButtonSpec::accessory)
    };

    struct Panel {
        ui::Text title {}, note {};
        style::Tone note_tone = style::Tone::neutral;
        uint8_t columns = 3;
        uint8_t cells = 0;
        std::array<Cell, max_cells> cell {};
    };

    ui::Chrome chrome = ui::no_chrome; ///< chrome.focus : tag(panneau, case) de la cible ciblée
    std::array<Panel, count> panel {};
};

namespace panels {

    /// Le tag de la case i du panneau p
    constexpr uint8_t tag(uint8_t p, uint8_t i) {
        return uint8_t(p * PanelsModel::max_cells + i);
    }
    constexpr Rect16 panel(uint8_t p) {
        return layout::row(style::page, PanelsModel::count, p);
    }
    /// La rangée de boutons, en bas du panneau
    constexpr Rect16 buttons(uint8_t p) {
        return layout::bottom(layout::inset(panel(p), style::pad_s), style::h_button_s);
    }
    /// Corps d'une case : les colonnes first à first + span - 1 de columns
    constexpr Rect16 cell(uint8_t p, uint8_t columns, uint8_t first, uint8_t span = 1) {
        return layout::join(layout::column(buttons(p), columns, first), layout::column(buttons(p), columns, uint8_t(first + span - 1)));
    }

} // namespace panels

void draw_panels(ui::Canvas &c, const PanelsModel &m);

} // namespace od3d
