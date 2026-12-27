/// @file
/// OneDrop3D (essai du 26/12) : « Modèle » (Réglages › Matériel), en page : la machine dessinée, les modèles de Prusa et les
/// pièces montées. Un modèle coche ses pièces ; on passe de l'un à n'importe quel autre, et une pièce absente se décoche.
/// « Appliquer » joue le passage : la nouvelle machine s'imprime de bas en haut, puis chaque pièce neuve s'enclenche ; sans
/// changement, « Voir l'animation » le montre seulement. Les écrans (screen_printer_model_od3d.hpp) remplissent les modèles, posent
/// les cibles et jouent les sons (ui_sounds::PassCue).
#pragma once

#include "layout_od3d.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>

namespace od3d {

/// Ce que Prusa vend en plus de la CORE One d'origine
enum class MachinePart : uint8_t { belts,
    joints,
    brush,
    vent,
    count };

struct PrinterModelModel {
    static constexpr uint8_t max_editions = 3, max_parts = uint8_t(MachinePart::count);
    /// Dans l'ordre de la molette
    enum Tag : uint8_t { tag_edition,
        tag_part = tag_edition + max_editions,
        tag_apply = tag_part + max_parts,
        tag_count };

    ui::Chrome chrome {}; ///< chrome.focus : la cible éclairée (Tag)
    std::array<const char *, max_editions> editions {}; ///< noms de Prusa, « CORE One+ Gen2 »
    std::array<MachinePart, max_parts> parts {}; ///< une par ligne
    uint8_t edition_count = 0, part_count = 0;
    uint8_t edition = 0; ///< celle des pièces cochées
    uint8_t on = 0; ///< pièces cochées, un bit par MachinePart
    bool changed = false; ///< pas encore appliqué : « Appliquer »
    bool can_apply = true;
};

/// Le passage d'un modèle à l'autre, en plein écran
struct PrinterPassModel {
    ui::Chrome chrome {};
    const char *before = nullptr, *after = nullptr; ///< leurs noms
    uint8_t on_before = 0, on_after = 0; ///< leurs pièces
    uint8_t lit = 0; ///< pièces neuves déjà enclenchées
    MachinePart mounting = MachinePart::count; ///< la dernière : elle et ce qu'elle apporte, sous la machine
    bool rising = false; ///< le trait est parti du bas
    bool done = false; ///< tout est monté : la coche, le reflet, les étincelles
    bool restart = false; ///< l'imprimante redémarre ensuite, et le dit

    constexpr uint8_t fresh() const { return uint8_t(on_after & ~on_before); }
};

namespace printer_model_page {
    inline constexpr int16_t card_w = 200; // style: la machine, le reste aux pièces
    inline constexpr Rect16 card = layout::left(style::page, card_w), right = layout::after(style::page, card_w);
    inline constexpr Rect16 name = layout::top(layout::inset(card, style::pad), style::line_h(style::font_title));
    inline constexpr Rect16 apply = layout::bottom(layout::inset(card, style::pad), style::h_button);
    /// La machine, de face : trois quarts de large pour un de haut
    constexpr Rect16 machine(Rect16 area) {
        return layout::centered(area, int16_t(area.Height() * 3 / 4), area.Height());
    }
    inline constexpr Rect16 drawing = machine(layout::above(layout::below(layout::inset(card, style::pad), style::line_h(style::font_title), style::pad_s), style::h_button, style::pad_s));
    /// « One », « One+ », « One+ Gen2 » : la place de leur nom
    constexpr Rect16 edition(uint8_t i, uint8_t n) {
        const Rect16 row = layout::top(right, style::h_button);
        return n == 3 ? layout::share(row, { 4, 5, 8 }, i, style::gap_s) : layout::column(row, n, i, style::gap_s);
    }
    constexpr Rect16 part(uint8_t i) {
        return layout::row(layout::below(right, style::h_button), PrinterModelModel::max_parts, i, 0);
    }
    /// La place de la pièce p dans le dessin, pour ne repeindre qu'elle
    Rect16 part_in(Rect16 machine, MachinePart p);

    // Le passage : la grande machine, deux lignes dessous, et la hauteur que parcourt le trait
    inline constexpr Rect16 pass_area = layout::inset(style::screen_rect, style::pad_l);
    inline constexpr Rect16 pass_text = layout::bottom(pass_area, int16_t(style::line_h(style::font_title) + style::line_h(style::font_body)));
    inline constexpr Rect16 pass_machine = machine(layout::above(pass_area, pass_text.Height(), style::pad));
    /// L'éclat d'une pièce qui s'enclenche : sa place et ce que son cadre gagne autour
    Rect16 burst(MachinePart p);
    /// Les étincelles de la fin, d'un côté puis de l'autre
    inline constexpr Rect16 sparks[] {
        Rect16::fromLTRB(pass_area.Left(), pass_machine.Top(), int16_t(pass_machine.Left() - style::pad_l), int16_t(pass_machine.Top() + pass_machine.Height())),
        Rect16::fromLTRB(int16_t(pass_machine.Left() + pass_machine.Width() + style::pad_l), pass_machine.Top(), int16_t(pass_area.Left() + pass_area.Width()), int16_t(pass_machine.Top() + pass_machine.Height())),
    };
    inline constexpr uint16_t pass_ms = 2100, burst_ms = 520, shine_ms = 650, sparks_ms = 1300;
} // namespace printer_model_page

void draw_printer_model(ui::Canvas &c, const PrinterModelModel &m);
void draw_printer_pass(ui::Canvas &c, const PrinterPassModel &m);

} // namespace od3d
