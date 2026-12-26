/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.10, fiche T106) : « Déplacer les axes » en page. La croix XY
/// (panneau et 9 touches carrées, l'origine XY au centre, les diagonales dans les coins), les colonnes Z et E (valeur
/// au-dessus, deux touches), le plan du plateau (puits : grille, réticule et point de la tête), la position, « Couper
/// moteurs », puis les pas dans le pied. L'écran (screen_move_od3d.hpp) remplit le modèle et pose une cible (ui::Zone)
/// par touche ; le plan touché, la tête y va.
#pragma once

#include "layout_od3d.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <img_resources.hpp>

namespace od3d {

struct MoveModel {
    /// Dans l'ordre de la molette (SPEC_G.md §3.17) : X-, X+, Y+, Y-, l'origine, les diagonales, Z, E, les pas, « Couper
    /// moteurs »
    enum Tag : uint8_t {
        tag_x_minus,
        tag_x_plus,
        tag_y_plus,
        tag_y_minus,
        tag_origin,
        tag_up_left,
        tag_up_right,
        tag_down_left,
        tag_down_right,
        tag_z_plus, ///< la touche du haut : le plateau monte (Z machine −, essai du 11/12)
        tag_z_minus, ///< la touche du bas : le plateau descend (Z machine +)
        tag_extrude,
        tag_retract,
        tag_step0, ///< + 0 à 3
        tag_motors = tag_step0 + 4,
        tag_count,
    };

    ui::Chrome chrome = ui::no_chrome; ///< chrome.focus : la touche ciblée (Tag)
    std::array<char, 12> z_text {}; ///< « Z 12.3 », « Z -- »
    std::array<char, 16> e_text {}; ///< « E 5.0 mm » poussés, « trop froid »
    bool locked = false; ///< une impression en cours, partie à distance : seuls les pas se choisissent encore
    bool cold = false; ///< buse froide : E en avertissement, Extruder et Rétracter grisées (elles disent pourquoi)
    std::array<char, 24> position {}; ///< « X125.0 Y110.0 »
    uint8_t step = 2; ///< pas choisi (0.1, 1, 10, 50 mm)
    bool head_known = false; ///< X et Y ont leur origine : réticule et point
    bool busy = false; ///< un G-code tourne, l'origine sans doute : le plan ne se touche pas
    point_i16_t head {}; ///< centre du point, en pixels (move::pixel_x, pixel_y)
    int16_t bed_x_mm = 250, bed_y_mm = 220; ///< plateau (X_BED_SIZE, Y_BED_SIZE) : la grille
};

namespace move {

    inline constexpr Rect16 body = layout::above(style::page, style::h_button); ///< au-dessus des pas
    inline constexpr int16_t cross_w = 3 * style::h_key + 4 * style::gap_s;
    inline constexpr Rect16 cross = layout::left(body, cross_w); ///< aussi haute que ses voisines
    /// Touche de la croix, rangée par rangée : 0 haut-gauche, 1 Y+, 2 haut-droite, 3 X-, 4 origine, 5 X+, 6 bas-gauche,
    /// 7 Y-, 8 bas-droite
    constexpr Rect16 cross_key(uint8_t cell) {
        return layout::cell(layout::inset(cross, style::gap_s), 3, 3, cell, style::gap_s);
    }
    inline constexpr Rect16 columns = layout::after(body, cross_w);
    /// 0 : Z, 1 : E, 2 : le plan, la position et « Couper les moteurs »
    constexpr Rect16 column(uint8_t i) {
        return layout::share(columns, { 7, 11, 18 }, i); // « Rétracter » et « Arrêt moteurs » entiers
    }
    /// « Z 270.0 » ou « -12.5 mm » en haut de la colonne i (0 ou 1), centré : il déborde dans les écarts voisins
    constexpr Rect16 value_line(uint8_t i) {
        const Rect16 r = layout::top(column(i), style::line_h(style::font_body));
        return Rect16(int16_t(r.Left() - style::gap), r.Top(), uint16_t(r.Width() + 2 * style::gap), r.Height());
    }
    /// Touche k (0 : en haut) de la colonne i (0 ou 1)
    constexpr Rect16 column_key(uint8_t i, uint8_t k) {
        return layout::row(layout::below(column(i), style::line_h(style::font_body), style::gap_s), 2, k);
    }
    inline constexpr Rect16 motors = layout::bottom(column(2), style::h_button);
    inline constexpr Rect16 position = layout::bottom(layout::above(column(2), style::h_button, style::gap_s), style::line_h(style::font_body));
    inline constexpr Rect16 map = layout::above(column(2), style::h_button + style::gap_s + style::line_h(style::font_body), style::gap_s);
    /// Où va le centre du point : loin des coins arrondis du puits
    inline constexpr Rect16 head_area = layout::inset(map, style::pad);

    inline constexpr int16_t step_title_w = 5 * style::char_w(style::font_body);
    inline constexpr Rect16 step_title = layout::left(layout::footer, step_title_w);
    constexpr Rect16 step(uint8_t i) {
        return layout::column(layout::after(layout::footer, step_title_w), 4, i);
    }

    /// Corps de la touche tag (les pas et « Couper les moteurs » compris)
    constexpr Rect16 key(uint8_t tag) {
        using M = MoveModel;
        constexpr uint8_t cells[] = { 3, 5, 1, 7, 4, 0, 2, 6, 8 }; // X-, X+, Y+, Y-, origine, diagonales
        return tag < M::tag_z_plus ? cross_key(cells[tag])
            : tag < M::tag_extrude ? column_key(0, tag - M::tag_z_plus)
            : tag < M::tag_step0   ? column_key(1, tag - M::tag_extrude)
            : tag < M::tag_motors  ? step(tag - M::tag_step0)
                                   : motors;
    }

    /// Plateau (mm) → pixel du plan, et retour (le toucher)
    constexpr int16_t pixel_x(float mm, float bed) {
        return int16_t(head_area.Left() + int(std::clamp(mm, 0.f, bed) * (head_area.Width() - 1) / bed + 0.5f));
    }
    constexpr int16_t pixel_y(float mm, float bed) {
        return int16_t(head_area.Top() + head_area.Height() - 1 - int(std::clamp(mm, 0.f, bed) * (head_area.Height() - 1) / bed + 0.5f));
    }
    constexpr float mm_x(int16_t x, float bed) {
        return std::clamp<int>(x - head_area.Left(), 0, head_area.Width() - 1) * bed / (head_area.Width() - 1);
    }
    constexpr float mm_y(int16_t y, float bed) {
        return std::clamp<int>(head_area.Top() + head_area.Height() - 1 - y, 0, head_area.Height() - 1) * bed / (head_area.Height() - 1);
    }

    /// Le réticule et le point de la tête en head : ce qu'un déplacement de la tête change sur le plan
    constexpr Rect16 crosshair_column(point_i16_t head) {
        return Rect16(head.x, map.Top(), style::line_w, map.Height());
    }
    constexpr Rect16 crosshair_row(point_i16_t head) {
        return Rect16(map.Left(), head.y, map.Width(), style::line_w);
    }
    constexpr Rect16 dot(point_i16_t head) {
        return layout::centered(Rect16(head.x, head.y, style::line_w, style::line_w), style::icon - 2, style::icon - 2);
    }

    enum class Arrow : uint8_t { none,
        up,
        down,
        left,
        right,
        up_left,
        up_right,
        down_left,
        down_right };
    /// Chevron tracé au trait (13 × 9 px, trait de 2 px ; d'angle : 9 px), centré sur at
    void chevron(ui::Canvas &c, point_i16_t at, Arrow a, Color color);
    /// Touche à chevron (croix, colonnes Z et E ; calage du mode stylo) : le chevron et son libellé centrés ensemble, ou
    /// le chevron seul (label vide). label_above : le libellé au-dessus (Y-, Z-). Inactive : grisée mais ciblable
    void arrow_key(ui::Canvas &c, Rect16 r, Arrow a, ui::Text label, bool label_above, ui::State st);
    /// Touche du plateau (colonne Z de « Déplacer » et du calage du mode stylo) : le chevron et, derrière lui, le
    /// plateau (un trait épais) ; up : le plateau monte vers la buse
    void bed_key(ui::Canvas &c, Rect16 r, bool up, ui::State st);

} // namespace move

void draw_move(ui::Canvas &c, const MoveModel &m);

} // namespace od3d
