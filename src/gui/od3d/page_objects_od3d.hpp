/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.8, fiche T104) : « Annuler des objets » en page. À gauche, le
/// plan du plateau à l'échelle (fenêtre directe de l'écran, ObjectMap, peinte point par point sur son puits), réduit à
/// la hauteur de la page ; à droite l'objet choisi (numéro et nom, état, place connue ou non), la légende des couleurs,
/// ‹ et ›, et « Annuler cet objet » ; la barre d'onglets en bas (O2 : elle manquait). L'écran (ScreenObjects,
/// screen_objects_od3d.hpp) remplit le modèle 4 fois par seconde et pose une cible (ui::Zone) sur chaque bouton.
#pragma once

#include "layout_od3d.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <algorithm>
#include <cstdint>

namespace od3d {

/// État d'un objet, dans l'ordre où ils se recouvrent sur le plan
enum class ObjectState : uint8_t {
    waiting, ///< à imprimer
    canceled,
    printing,
};

/// Couleur d'un objet sur le plan et dans la légende
inline Color object_fill(ObjectState s) {
    switch (s) {
    case ObjectState::printing:
        return style::accent;
    case ObjectState::canceled:
        return style::danger_fill;
    default:
        return style::target;
    }
}

struct ObjectsModel {
    /// Les cibles, dans l'ordre de la molette
    enum Tag : uint8_t { tag_previous, tag_next, tag_cancel, tags };

    ui::Chrome chrome {}; ///< chrome.focus : la cible qui a le focus (Tag)
    float bed_x = 0, bed_y = 0; ///< plateau [mm] : la taille du plan
    bool chosen = false; ///< un objet est choisi (il y en a)
    ui::Text label {}; ///< « 3 · Nom »
    ObjectState state = ObjectState::waiting;
    bool placed = false; ///< sa place sur le plan est connue
    bool can_step = false; ///< ‹ et › : plus d'un objet
    bool can_cancel = false; ///< un objet choisi, pas encore annulé
};

namespace objects {
    /// Le plan du plateau, à l'échelle, le plus grand possible à gauche de la colonne (20 caractères : « 3 · Shape-Box id:2 »)
    constexpr Rect16 map(float bed_x, float bed_y) {
        const float max_w = style::page.Width() - style::gap - 20 * style::char_w(style::font_body);
        const float scale = bed_x > 0 && bed_y > 0 ? std::min(max_w / bed_x, style::page.Height() / bed_y) : 0;
        return Rect16(style::page.Left(), style::page.Top(), uint16_t(bed_x * scale + 0.5f), uint16_t(bed_y * scale + 0.5f));
    }
    /// La colonne de droite
    constexpr Rect16 column(Rect16 map) {
        return layout::after(style::page, map.Width(), style::gap);
    }
    constexpr Rect16 cancel(Rect16 map) {
        return layout::bottom(column(map), style::h_button);
    }
    /// ‹ (i = 0) et › (i = 1), au-dessus d'« Annuler cet objet »
    constexpr Rect16 step(Rect16 map, uint8_t i) {
        return layout::column(layout::bottom(layout::above(column(map), style::h_button), style::h_button), 2, i);
    }
    /// L'objet choisi et la légende
    constexpr Rect16 info(Rect16 map) {
        return layout::above(layout::above(column(map), style::h_button), style::h_button);
    }
    constexpr Rect16 target(Rect16 map, uint8_t tag) {
        return tag == ObjectsModel::tag_cancel ? cancel(map) : step(map, tag);
    }

    // CORE One 250 × 220, CORE One L 301 × 275, INDX 250 × 205,5 : la colonne garde ses 20 caractères
    static_assert(map(250, 220).Height() <= style::page.Height() && column(map(250, 220)).Width() >= 20 * style::char_w(style::font_body));
    static_assert(map(301, 275).Height() <= style::page.Height() && column(map(301, 275)).Width() >= 20 * style::char_w(style::font_body));
    static_assert(map(250, 205.5f).Height() <= style::page.Height() && column(map(250, 205.5f)).Width() >= 20 * style::char_w(style::font_body));
    static_assert(info(map(250, 220)).Height() >= style::line_h(style::font_title) + style::gap_s + 6 * style::line_h(style::font_body),
        "nom, état, place, consigne et les 3 lignes de la légende");
} // namespace objects

/// Le contenu : le fond de la page, le puits du plan, la colonne de droite (l'en-tête et les onglets sont des fenêtres
/// de l'écran ; le plan est sa fenêtre directe)
void draw_objects(ui::Canvas &c, const ObjectsModel &m);

} // namespace od3d
