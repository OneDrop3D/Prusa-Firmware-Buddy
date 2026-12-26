/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.10, fiche T106) : la fiche d'une bobine en page, une feuille
/// (ui::Sheet) haute : la tête (bobine, nom, état) et « Fermer », l'action principale et le PA, trois actions, trois
/// puces. La fiche (spool_sheet_od3d.cpp) remplit le modèle et pose une cible (ui::Zone) par bouton ; la poignée tirée
/// au doigt reste un dessin direct de la fiche.
#pragma once

#include "layout_od3d.hpp"
#include "spool_draw.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>
#include <img_resources.hpp>

namespace od3d {

struct SpoolSheetModel {
    /// Dans l'ordre de la molette (celui de la maquette) : « Fermer » en dernier
    enum Tag : uint8_t { tag_main, tag_calibrate, tag_change, tag_material, tag_usage, tag_preload, tag_eject, tag_cut, tag_close, tag_count };

    struct Action {
        ui::Text label {};
        const img::Resource *icon = nullptr;
        ui::Look look = ui::Look::raised;
        bool enabled = true;
        bool shown = true; ///< emplacement vide, INDX : seuls l'action principale et « Fermer »
    };

    uint8_t focus = ui::no_focus; ///< le bouton ciblé (Tag) ; une feuille n'a ni en-tête ni onglets
    spool::Look look {};
    bool loaded = false; ///< anneau accent autour de la bobine
    std::array<char, 40> name {}; ///< « Emplacement 2 · PLA blanc »
    std::array<char, 72> status {}; ///< « Pas chargé · ~523 g · 215/60° »
    bool warning = false; ///< l'état est une alerte (bientôt vide, pointe du filament qui dérive)
    bool main_alone = false; ///< emplacement vide, INDX : l'action principale seule, en grand (spool_sheet::main_alone)
    std::array<Action, tag_count> actions {};
};

namespace spool_sheet {

    inline constexpr ui::SheetSize size = ui::SheetSize::large;
    inline constexpr Rect16 inner = ui::sheet_inner(size);
    /// La tête : la bobine, le nom et l'état, puis « Fermer » en dernière colonne, comme dans nos autres feuilles
    inline constexpr Rect16 head = layout::top(inner, style::spool_xl);
    inline constexpr int16_t close_w = text::width("Schließen") + 2 * style::pad_s; ///< le plus long « Fermer »
    inline constexpr Rect16 under_head = layout::below(inner, head.Height());
    inline constexpr Rect16 main_row = layout::top(under_head, style::h_button);
    inline constexpr Rect16 under_main = layout::below(under_head, style::h_button);
    inline constexpr Rect16 actions_row = layout::top(under_main, style::h_button);
    inline constexpr Rect16 chips_row = layout::top(layout::below(under_main, style::h_button), style::h_button_s);
    static_assert(chips_row.Height() == style::h_button_s, "la fiche loge ses quatre rangées");

    /// Corps du bouton tag
    constexpr Rect16 action(uint8_t tag) {
        using M = SpoolSheetModel;
        switch (tag) {
        case M::tag_main: // deux des trois colonnes des rangées du dessous
            return layout::join(layout::column(main_row, 3, 0), layout::column(main_row, 3, 1));
        case M::tag_calibrate:
            return layout::column(main_row, 3, 2);
        case M::tag_change:
        case M::tag_material:
        case M::tag_usage:
            return layout::column(actions_row, 3, tag - M::tag_change);
        case M::tag_preload:
        case M::tag_eject:
        case M::tag_cut:
            return layout::column(chips_row, 3, tag - M::tag_preload);
        default:
            return layout::centered(layout::right(head, close_w), close_w, style::h_button_s);
        }
    }
    /// Bobine, nom et état : à gauche de « Fermer »
    inline constexpr Rect16 identity = layout::before(head, close_w);
    /// L'action principale quand elle est seule : toute la largeur, haute de deux rangées, au milieu de la place des trois
    inline constexpr Rect16 main_alone = layout::centered(layout::join(main_row, chips_row), main_row.Width(), 2 * style::h_button + style::gap);

} // namespace spool_sheet

/// La feuille et ses boutons ; dessous, la page de l'écran (ui::Sheet, under) ou le fond
void draw_spool_sheet(ui::Canvas &c, const SpoolSheetModel &m);

} // namespace od3d
