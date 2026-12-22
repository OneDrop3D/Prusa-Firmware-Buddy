/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.10, fiche T106) : la mise à jour du MMU par l'USB en page : ce
/// qui se passe, les gestes en liste d'étapes, la barre de l'écriture par le port avant, l'état en note, le
/// pied à deux boutons (« Installer » / « Réessayer » par le port avant, « Terminer » / « Fermer »). L'écran
/// (screen_mmu_usb_od3d.hpp) remplit le modèle et pose les cibles.
#pragma once

#include "layout_od3d.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>

namespace od3d {

struct MmuUsbModel {
    /// Dans l'ordre de la molette
    enum Tag : uint8_t { tag_install, tag_action, tag_count };
    static constexpr uint8_t note_lines = 3;

    ui::Chrome chrome {}; ///< chrome.focus : le bouton ciblé (Tag)
    ui::Text info {}; ///< ce qui se passe, deux lignes
    std::array<ui::StepSpec, 4> steps {}; ///< les gestes, dans l'ordre ; par le port avant, leur repère suit ce que l'on voit
    uint8_t step_count = 0;
    std::array<char, 160> state {}; ///< l'état, coupé en lignes par l'écran
    style::Tone tone = style::Tone::neutral; ///< de l'état : échec, réussite (audit du 22/12, n° 88)
    bool bar = false; ///< écriture par le port avant : la barre
    uint8_t percent = 0;
    bool install = false; ///< par le port avant : « Installer »
    bool retry = false; ///< « Réessayer » à la place d'« Installer »
    bool waiting = true; ///< « Terminer » (le MMU attend), sinon « Fermer »
    bool verified = false; ///< par le port avant : écrit et relu ; avant, « Terminer » abandonne : « Annuler »
    std::array<bool, tag_count> enabled {};
};

namespace mmu_usb_page {
    inline constexpr Rect16 body = layout::body(MmuUsbModel::note_lines);
    inline constexpr Rect16 bar = layout::bottom(body, style::h_bar);
    inline constexpr Rect16 info = layout::top(body, 2 * style::line_h(style::font_body));
    inline constexpr Rect16 steps = layout::above(layout::below(body, info.Height()), style::h_bar, 0);
    /// L'action principale en bas à gauche (STYLE.md § 6) : « Installer » (port avant seulement), ou sinon « Terminer » ;
    /// « Terminer » / « Fermer » en dernière colonne quand « Installer » est là
    constexpr Rect16 button(uint8_t tag, bool install) {
        return layout::footer_button(tag == MmuUsbModel::tag_install || !install ? 0 : 2);
    }
} // namespace mmu_usb_page

void draw_mmu_usb(ui::Canvas &c, const MmuUsbModel &m);

} // namespace od3d
