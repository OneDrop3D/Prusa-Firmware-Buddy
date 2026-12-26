/// @file
/// OneDrop3D (T188) : le test de frottement du MMU en page, au gabarit « écran de mesure » (doc/od3d/STYLE.md §7), sur la
/// forme de page_mmu_speed_od3d. Trois vues : avant (ce que fait le test), pendant (le cycle, la phase du MMU, le gros
/// bouton « J'entends frotter »), après (les nombres et la bobine en titre, le verdict, les trois phases, les frottements
/// entendus). La note, puis le pied « Démarrer » (« Annuler » pendant le test) et le nombre de cycles avec la durée.
/// L'écran (screen_mmu_rub_od3d.hpp) remplit le modèle et pose les cibles.
#pragma once

#include "layout_od3d.hpp"
#include "page_calibrations_od3d.hpp" // measure_body
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>
#include <img_resources.hpp>

namespace od3d {

struct MmuRubModel {
    /// Dans l'ordre de la molette : le gros bouton (pendant le test), puis le pied
    enum Tag : uint8_t { tag_rub, tag_action, tag_cycles, tag_speed, tag_count };
    enum class View : uint8_t { before, during, after };
    static constexpr uint8_t note_lines = 2;

    /// Une phase chronométrée, après le test
    struct PhaseLine {
        ui::Text name {}; ///< en mots simples
        std::array<char, 24> range {}; ///< « 2.1 - 2.4 s »
        bool irregular = false; ///< repère d'avertissement
    };

    ui::Chrome chrome = ui::no_chrome; ///< chrome.focus : la cible (Tag)
    View view = View::before;
    // Pendant
    std::array<char, 24> cycle {}; ///< « Cycle 7 / 25 »
    ui::Text phase {}; ///< la phase du MMU en ce moment
    std::array<char, 24> left {}; ///< « reste ~9 min »
    std::array<char, 32> heard {}; ///< « Frottement noté : 3 » ; vide avant le premier appui
    // Après
    ui::Text verdict {};
    style::Tone tone = style::Tone::neutral; ///< son repère : danger (erreur), warning (glissement, réessais), ok
    std::array<char, 64> counts {}; ///< « Cycles 25/25, erreurs 0, réessais 1 », titre du panneau
    std::array<char, 24> slot {}; ///< « Bobine 2 », à droite du titre (relecture M10)
    std::array<PhaseLine, 3> phases {}; ///< entrée dans le sélecteur, arrivée à l'extrudeur, retour vers le MMU
    std::array<char, 96> rubs {}; ///< « Frottements : 4 », '\n', « Surtout : Retour au MMU » (à droite, sur la même ligne)
    // Toujours
    std::array<char, 160> note {}; ///< refus et ce qu'il faut faire, conseil, consigne
    style::Tone note_tone = style::Tone::neutral;
    bool busy = false; ///< « Annuler » à la place de « Démarrer »
    std::array<char, 32> cycles {}; ///< « 25 cycles (~13 min) »
    bool speed = false; ///< la note conseille la vitesse de Prusa : un bouton ouvre son écran
    std::array<bool, tag_count> enabled {};
};

namespace mmu_rub_page {
    inline constexpr Rect16 body = measure_body(MmuRubModel::note_lines);
    /// Pendant le test : le cycle et la phase en haut, le gros bouton « J'entends frotter » dessous
    inline constexpr Rect16 status = layout::share_rows(body, { 1, 1 }, 0);
    inline constexpr Rect16 rub = layout::share_rows(body, { 1, 1 }, 1);

    /// Le corps d'une cible : le gros bouton, puis les boutons du pied, deux ou trois (speed : la note conseille « Vitesse MMU »)
    constexpr Rect16 target(uint8_t tag, bool speed = false) {
        return tag == MmuRubModel::tag_rub ? rub : layout::footer_button(uint8_t(tag - MmuRubModel::tag_action), speed ? 3 : 2);
    }
} // namespace mmu_rub_page

void draw_mmu_rub(ui::Canvas &c, const MmuRubModel &m);

} // namespace od3d
