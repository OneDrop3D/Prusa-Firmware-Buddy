/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.6, fiche T102) : la feuille de l'éditeur de valeur
/// (ValueEditor, value_editor_od3d.hpp), grande feuille du moteur (ui::SheetSize::large) : le nom de la valeur, « - » et
/// « + » ronds (inactifs en butée), la valeur en grands chiffres et son unité, la barre de la plage, « Annuler » et
/// « OK ». Pas de focus : la molette règle la valeur. Les rectangles servent aussi aux touchers de l'éditeur.
#pragma once

#include "layout_od3d.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace od3d {

struct ValueModel {
    ui::Text label {}; ///< le nom de la valeur (la 1re ligne du libellé de la ligne de liste)
    ui::Text unit {}; ///< après les chiffres ; une valeur spéciale (« Arrêt ») : seule, au milieu
    std::array<char, 12> digits {}; ///< « 215 », « 0.40 » ; vide : valeur spéciale
    std::array<char, 12> low {}, high {}; ///< les limites, sous les bouts de la barre
    uint16_t permille = 0; ///< position sur la barre, de 0 à 1000
    bool can_lower = true, can_raise = true; ///< « - » et « + » : inactifs en butée
    uint8_t pressed = ui::no_focus; ///< la touche sous le doigt (value_sheet::key), éclairée
};

namespace value_sheet {
    inline constexpr ui::SheetSize size = ui::SheetSize::large;

    /// Entre le titre et les boutons, toute la largeur de la feuille
    constexpr Rect16 middle() {
        return Rect16(ui::sheet_inner(size).Left(), ui::sheet_text(size).Top(), ui::sheet_inner(size).Width(), ui::sheet_text(size).Height());
    }
    /// La rangée « - », valeur, « + » (haute des chiffres)
    constexpr Rect16 keys() {
        return layout::top(middle(), style::line_h(style::font_hero));
    }
    constexpr Rect16 minus() {
        return layout::centered(layout::left(keys(), style::h_key), style::h_key, style::h_key);
    }
    constexpr Rect16 plus() {
        return layout::centered(layout::right(keys(), style::h_key), style::h_key, style::h_key);
    }
    /// Les chiffres et l'unité, entre « - » et « + »
    constexpr Rect16 digits() {
        return layout::after(layout::before(keys(), style::h_key), style::h_key);
    }
    /// Où le doigt règle la valeur : sous la rangée, jusqu'au-dessus des boutons (plus haut que la barre)
    constexpr Rect16 track() {
        return layout::below(middle(), style::line_h(style::font_hero));
    }
    /// La ligne des limites, au bas de la bande
    constexpr Rect16 limits() {
        return layout::bottom(track(), style::line_h(style::font_body));
    }
    constexpr Rect16 bar() {
        return layout::centered(layout::above(track(), limits().Height(), 0), track().Width(), style::h_bar);
    }
    /// L'action principale en bas à gauche (STYLE.md § 6) : « OK », puis « Annuler »
    constexpr Rect16 ok() {
        return ui::sheet_button(size, 0, 2);
    }
    constexpr Rect16 cancel() {
        return ui::sheet_button(size, 1, 2);
    }
    enum Key : uint8_t { key_minus,
        key_plus,
        key_ok,
        key_cancel,
        key_count };
    constexpr Rect16 key(uint8_t i) {
        return i == key_minus ? minus() : i == key_plus ? plus()
            : i == key_ok                               ? ok()
                                                        : cancel();
    }
    /// La touche sous at, ou la plus proche à 1 mm (6 px) comme les autres cibles (Targets::touched) ; key_count : aucune.
    /// La barre passe avant : un toucher sur elle reste le sien (audit du 22/12, n° 145)
    constexpr uint8_t key_at(point_ui16_t at) {
        uint8_t found = key_count;
        constexpr int touch_slop = 6; // style: 1 mm, comme Targets::touched
        for (int i = 0, best = touch_slop + 1; i < key_count && !track().Contain(at); ++i) {
            const Rect16 r = key(uint8_t(i));
            const int d = std::max({ r.Left() - at.x, at.x - r.Right(), r.Top() - at.y, at.y - r.Bottom(), 0 });
            if (d < best) {
                best = d;
                found = uint8_t(i);
            }
        }
        return found;
    }
    /// Réglage en direct (Live Z) : la valeur quand le doigt a fait dx points sur la barre depuis la valeur from. Sans saut, et
    /// jamais au-delà des bouts de la barre ; une valeur qui en était déjà sortie (molette) n'y est pas ramenée d'un coup
    constexpr float live_drag(float from, int dx, float bar_min, float bar_max) {
        return std::clamp(from + float(dx) * (bar_max - bar_min) / bar().Width(), std::min(bar_min, from), std::max(bar_max, from));
    }
    static_assert(live_drag(0, 0, -1, 1) == 0 && live_drag(0, bar().Width(), -1, 1) == 1 && live_drag(0, -2 * bar().Width(), -1, 1) == -1);
    static_assert(live_drag(-2, 0, -1, 1) == -2 && live_drag(-2, -bar().Width(), -1, 1) == -2 && live_drag(-2, bar().Width(), -1, 1) == 0);
    static_assert(key_at({ uint16_t(minus().Left() - 3), uint16_t(minus().Top()) }) == key_minus && key_at({ uint16_t(minus().Left() - 9), uint16_t(minus().Top()) }) == key_count);
} // namespace value_sheet

/// La feuille entière (la page dessous est peinte par ui::Sheet) : corps, titre, touches, valeur, barre, boutons
void draw_value_editor(ui::Canvas &c, const ValueModel &m);

} // namespace od3d
