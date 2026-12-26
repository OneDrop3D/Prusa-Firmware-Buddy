/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.10, fiche T106) : l'assistant « Changer la bobine » et
/// l'utilisation d'une bobine en pages.
/// - Assistant : le bandeau des 3 étapes ; aux étapes 1 et 2, le panneau de l'image (la bobine, des flèches, la case
///   « MMU n »), un titre et deux lignes ; à l'étape 3, les 6 matières et « Autre », les 9 couleurs (boutons ronds), les 6 poids ;
///   le pied : le bouton principal, « Bobine entamée » (une bobine posée), « Annuler ».
/// - Utilisation : le panneau de la bobine à gauche, trois lignes réglables (chevron) à droite, une note de trois
///   lignes, « Bobine pleine ».
/// Les écrans (screen_spool_od3d.hpp) remplissent les modèles et posent une cible (ui::Zone) par bouton.
#pragma once

#include "layout_od3d.hpp"
#include "spool_draw.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <img_resources.hpp>
#include <string_view>

namespace od3d {

// ---- Assistant « Changer la bobine » ----

struct ChangeSpoolModel {
    static constexpr uint8_t materials = 7, paints = 9, weights = 6; ///< matières : 6 de la liste, puis « Autre » (MMU-4)
    /// Dans l'ordre de la molette : matières, couleurs, poids, le pied de gauche à droite
    enum Tag : uint8_t {
        tag_material0 = 0,
        tag_paint0 = tag_material0 + materials,
        tag_weight0 = tag_paint0 + paints,
        tag_primary = tag_weight0 + weights,
        tag_partial, ///< étape 3 : la bobine posée n'est pas pleine, son reste est demandé
        tag_cancel,
        tag_count,
    };

    ui::Chrome chrome = ui::no_chrome; ///< chrome.focus : la cible ciblée (Tag)
    std::array<ui::StepSpec, 3> steps {}; ///< « 1 · Retirer », « 2 · Insérer », « 3 · Choisir »
    uint8_t step = 1; ///< 1 retirer, 2 insérer, 3 choisir
    // Étapes 1 et 2
    spool::Look picture {}; ///< la bobine qui sort (1) ou la bobine neuve (2)
    uint8_t slot = 0; ///< la case « MMU n » (0 à 4)
    std::array<char, 40> title {};
    std::array<char, 112> text {}; ///< deux lignes au plus
    // Étape 3
    std::array<ui::Text, materials> material {};
    std::array<spool::Look, paints> paint {};
    ui::Text paint_name {}; ///< sous la couleur choisie (« vert ») ; au milieu quand aucune de la liste ne l'est
    std::array<ui::Text, weights> weight {};
    uint8_t material_chosen = 0; ///< change_spool::kept_material : « Autre », la matière hors de la liste
    int8_t paint_chosen = -1; ///< -1 : la couleur du préréglage ; -2 : celle de la bobine, hors de la liste
    uint8_t weight_chosen = 0;
    // Pied
    ui::Text primary {};
    bool primary_enabled = true;
    bool waiting = false; ///< étape 2 : le MMU attend le filament, le bouton principal le dit
    bool partial = false; ///< étape 3 : « Bobine entamée » dans le pied
    spool::Look done {}; ///< étape 3 : la bobine du choix devant « Terminé · … »
};

namespace change_spool {

    // Matières de l'étape 3 (SPEC_G.md §3.6) ; le TPU s'appelle FLEX chez Prusa
    inline constexpr std::array<const char *, ChangeSpoolModel::materials - 1> material_names { "PLA", "PETG", "ASA", "PC", "FLEX", "PVB" };
    /// Matière hors de la liste (ABS, PA, filament perso…) : la 7e case, « Autre » (MMU-4 : la liste des filaments de
    /// Prusa), qui montre son nom ; celle de la bobine à l'ouverture
    inline constexpr uint8_t kept_material = material_names.size();

    /// Matière présélectionnée pour une bobine name ; vide (pas de bobine) : la première
    constexpr uint8_t material_index(std::string_view name) {
        uint8_t i = 0;
        while (!name.empty() && i < material_names.size() && name != material_names[i]) {
            ++i;
        }
        return i;
    }

    inline constexpr Rect16 band = layout::top(style::page, style::h_chip);
    /// Sous le bandeau, jusqu'au pied
    inline constexpr Rect16 body = layout::above(layout::below(style::page, style::h_chip), style::h_button);
    // Étapes 1 et 2 : le panneau de l'image, puis un titre et deux lignes
    inline constexpr Rect16 text = layout::bottom(body, 2 * style::line_h(style::font_body));
    inline constexpr Rect16 title = layout::bottom(layout::above(body, text.Height(), style::gap_s), style::line_h(style::font_title));
    inline constexpr Rect16 picture = layout::above(layout::above(body, text.Height(), style::gap_s), title.Height());
    /// Largeur d'une ligne du texte
    inline constexpr int16_t text_w = text.Width() - 2 * style::pad;
    // Étape 3 : une rangée de matières, une de couleurs, une de poids
    inline constexpr Rect16 materials_row = layout::top(body, style::h_button_s);
    inline constexpr Rect16 paints_row = layout::top(layout::below(body, style::h_button_s), style::h_button);
    /// Le nom de la couleur choisie, sous les bobines
    inline constexpr Rect16 paint_line = layout::top(layout::below(body, style::h_button_s + style::gap + style::h_button, style::gap_s), style::line_h(style::font_body));
    inline constexpr Rect16 weights_row = layout::top(layout::below(body, style::h_button_s + style::gap + style::h_button + paint_line.Height()), style::h_button_s);
    static_assert(weights_row.Height() == style::h_button_s, "l'étape 3 tient sous le bandeau");

    /// Corps de la cible tag ; partial : le pied a aussi « Bobine entamée »
    constexpr Rect16 target(uint8_t tag, bool partial = true) {
        using M = ChangeSpoolModel;
        if (tag < M::tag_paint0) {
            // « Autre », la 7e, plus large : elle montre aussi le nom d'un filament personnel, 7 lettres (audit du 22/12, n° 87)
            return layout::share(materials_row, { 2, 2, 2, 2, 2, 2, 3 }, tag - M::tag_material0, style::gap_s);
        }
        if (tag < M::tag_weight0) {
            const Rect16 cell = layout::column(paints_row, M::paints, tag - M::tag_paint0);
            return layout::centered(cell, style::h_button, style::h_button); // un bouton rond
        }
        if (tag < M::tag_primary) {
            return layout::column(weights_row, M::weights, tag - M::tag_weight0, style::gap_s);
        }
        if (partial) {
            return layout::share(layout::footer, { 5, 2, 2 }, tag - M::tag_primary, style::gap_s);
        }
        return layout::share(layout::footer, { 3, 1 }, tag == M::tag_primary ? 0 : 1, style::gap_s);
    }

    static_assert(target(ChangeSpoolModel::tag_material0 + kept_material).Width() - 2 * style::pad_s >= text::width("PETG-CF"), "7 lettres dans « Autre »");
    static_assert(target(ChangeSpoolModel::tag_material0).Width() - 2 * style::pad_s >= text::width("PETG"), "PETG, FLEX dans les autres");
    static_assert(target(ChangeSpoolModel::tag_weight0).Width() - 2 * style::pad_s >= text::width("Andere"), "« Autre » en allemand");

} // namespace change_spool

void draw_change_spool(ui::Canvas &c, const ChangeSpoolModel &m);

// ---- Utilisation d'une bobine ----

struct SpoolUsageModel {
    enum Tag : uint8_t { tag_net, tag_remaining, tag_alert, tag_full, tag_count };

    ui::Chrome chrome = ui::no_chrome; ///< chrome.focus : la cible ciblée (Tag)
    spool::Look look {};
    std::array<char, 16> weight {}; ///< « 523 g », « - »
    std::array<char, 24> detail {}; ///< « ~175 m · 52 % »
    std::array<char, 24> name {}; ///< « PLA blanc »
    bool low = false; ///< sous le seuil d'alerte : reste « à faire », « Bientôt vide »
    std::array<std::array<char, 16>, 3> values {}; ///< poids net, reste, alerte
    std::array<bool, tag_count> enabled {};
    std::array<char, 112> note {}; ///< trois lignes au plus
};

namespace spool_usage_page {

    // {1, 2} et non {3, 5} : « Peso netto (nuova) » (18 caractères), sa valeur et le chevron tiennent sur une ligne
    inline constexpr Rect16 card = layout::share(style::page, { 1, 2 }, 0);
    inline constexpr Rect16 side = layout::share(style::page, { 1, 2 }, 1);
    inline constexpr Rect16 full = layout::bottom(side, style::h_button);
    inline constexpr int16_t note_h = 3 * style::line_h(style::font_body);
    inline constexpr Rect16 rows = layout::above(layout::above(side, style::h_button), note_h, style::gap_s);
    /// La note, des lignes au bouton, à pad des bords
    inline constexpr Rect16 note = Rect16::fromLTRB(int16_t(side.Left() + style::pad), int16_t(rows.Top() + rows.Height()), int16_t(side.Left() + side.Width() - style::pad), full.Top());
    static_assert(rows.Height() >= 3 * style::h_row_min, "les lignes, la note, puis « Bobine pleine »");

    constexpr Rect16 target(uint8_t tag) {
        return tag == SpoolUsageModel::tag_full ? full : layout::row(rows, 3, tag, 0);
    }

} // namespace spool_usage_page

void draw_spool_usage(ui::Canvas &c, const SpoolUsageModel &m);

} // namespace od3d
