/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.10, fiche T106) : la vitesse de la poulie en page, au gabarit
/// « écran de mesure » (doc/od3d/STYLE.md §7) : la vitesse envoyée au MMU (celle de Prusa, le gain mesuré), les
/// paliers de M2002 (vitesse, durée du cycle), la note, le pied « Lancer » (« Annuler » pendant la mesure),
/// « Emplacement n », « Valeur Prusa ». L'écran (screen_mmu_speed_od3d.hpp) remplit le modèle et pose les cibles.
///
/// Aussi measure::note_columns et page_columns, les largeurs que les écrans de mesure de l'Atelier donnent à
/// text::wrap (la coupure des paragraphes, text_od3d.hpp).
#pragma once

#include "layout_od3d.hpp"
#include "style_od3d.hpp"
#include "text_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <img_resources.hpp>

namespace od3d {

namespace measure {

    /// Caractères d'une ligne de ui::note (la phrase est à droite de la tuile d'icône, à pad des bords)
    inline constexpr size_t note_columns = (style::page.Width() - 3 * style::pad - style::icon_tile) / style::char_w(style::font_body);
    /// Caractères d'une ligne d'un paragraphe de toute la largeur de la page
    inline constexpr size_t page_columns = style::page.Width() / style::char_w(style::font_body);

} // namespace measure

struct MmuSpeedModel {
    enum Tag : uint8_t { tag_action, tag_slot, tag_prusa };
    static constexpr uint8_t max_cycles = 8;
    static constexpr uint8_t note_lines = 3;
    /// Un cycle : pas fait (« -- »), en cours (« ... »), passé, non passé
    enum class Cycle : uint8_t { none, running, passed, failed };

    ui::Chrome chrome {}; ///< chrome.focus : le bouton ciblé (Tag)
    std::array<char, 16> speed {}; ///< « 120 mm/s » : la vitesse envoyée au MMU
    bool faster = false; ///< plus vite que Prusa : en accent
    std::array<char, 32> prusa {}; ///< « Prusa 95 mm/s »
    std::array<char, 64> gain {}; ///< « Chaque changement -2.4 s (mesuré) »
    uint8_t cycles = 0; ///< colonnes des paliers, la dernière est la vérification (en accent)
    std::array<std::array<char, 6>, max_cycles> level {}; ///< « 105 »
    std::array<std::array<char, 8>, max_cycles> time {}; ///< « 31.2 », « ... », « -- »
    std::array<Cycle, max_cycles> cycle {};
    std::array<char, 192> note {}; ///< coupée en lignes par l'écran (measure::wrap)
    style::Tone tone = style::Tone::neutral; ///< de la note : échec, refus, réussite (audit du 22/12, n° 88)
    bool busy = false; ///< la mesure tourne : « Annuler » à la place de « Lancer »
    std::array<char, 24> slot {}; ///< « Emplacement 2 »
    std::array<bool, 3> enabled {}; ///< par Tag
};

namespace mmu_speed_page {
    inline constexpr Rect16 body = layout::body(MmuSpeedModel::note_lines);
    /// Le panneau de la vitesse, puis celui des paliers
    inline constexpr Rect16 speed = layout::share_rows(body, { 4, 5 }, 0);
    inline constexpr Rect16 levels = layout::share_rows(body, { 4, 5 }, 1);
} // namespace mmu_speed_page

void draw_mmu_speed(ui::Canvas &c, const MmuSpeedModel &m);

} // namespace od3d
