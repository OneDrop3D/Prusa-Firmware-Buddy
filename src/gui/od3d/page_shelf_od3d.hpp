/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.10, fiche T106) : l'étagère de l'onglet Atelier en page (§6.3,
/// page 7). Une carte par outil lu à l'exécution (MMU3 : 5, sans MMU : 1, INDX : ses têtes, deux rangées au-delà de 5) :
/// numéro, bobine, matière, reste ; la chargée en relief, remontée, et « Chargé » dessous. Puis les raccourcis (tuiles). Le choix
/// d'une bobine (ScreenSlotPick) est la même page, l'aide d'une ligne au-dessus et sans raccourcis. Les écrans
/// (screen_mmu_od3d.hpp) remplissent le modèle et posent une cible (ui::Zone) par carte et par raccourci.
#pragma once

#include "layout_od3d.hpp"
#include "spool_draw.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>
#include <img_resources.hpp>
#include <optional>

namespace od3d {

/// La couleur que le fichier demande : une pastille ; sans couleur, un rond vide et « ? » (jamais une couleur inventée)
void file_dot(ui::Canvas &c, Rect16 r, const std::optional<Color> &colour);

/// Un outil du fichier et sa bobine, côte à côte (17/12) : à gauche ce que le fichier demande, à droite la bobine choisie
struct SpoolPair {
    std::optional<Color> file {}; ///< nullopt : pas de couleur dans le fichier (spool_assign::file_colour)
    std::array<char, 24> tool {}; ///< « Outil 2 · PLA »
    std::array<char, 24> asked {}; ///< « orange », « pas de couleur »
    spool::Look look {};
    std::array<char, 24> slot {}; ///< « 3 · PLA »
    std::array<char, 24> name {}; ///< « blanc »
    bool warn = false; ///< la bobine n'a pas la matière ou la couleur demandée
    bool operator==(const SpoolPair &) const = default;
};

/// Paramètres › « Bobines » : une ligne par outil que le fichier emploie ; un clic choisit sa bobine
struct SpoolMapModel {
    static constexpr uint8_t max = 5; ///< MMU3

    ui::Chrome chrome {}; ///< chrome.focus : la ligne ciblée
    std::array<SpoolPair, max> pairs {};
    uint8_t count = 0;
    bool open = false; ///< les bobines peuvent encore changer : le chevron
};

namespace spool_map {
    inline constexpr Rect16 titles = layout::top(style::page, style::line_h(style::font_body));
    constexpr Rect16 row(uint8_t count, uint8_t i) {
        const Rect16 area = layout::below(style::page, titles.Height(), style::gap_s);
        const int16_t pitch = layout::row(area, SpoolMapModel::max, 0, style::gap_s).Height() + style::gap_s;
        const int16_t h = count < SpoolMapModel::max ? int16_t(style::h_tile) : int16_t(pitch - style::gap_s);
        return Rect16(area.Left(), int16_t(area.Top() + i * (h + style::gap_s)), area.Width(), h);
    }
    static_assert(row(SpoolMapModel::max, 0).Height() + 2 * style::ring >= style::h_button, "cinq outils : des cibles de 40 px avec leur anneau");
} // namespace spool_map

void draw_spool_map(ui::Canvas &c, const SpoolMapModel &m);

struct ShelfModel {
    static constexpr uint8_t max_cards = 8; ///< INDX : 8 têtes (VirtualToolIndex::count)
    static constexpr uint8_t max_shortcuts = 5;
    enum Tag : uint8_t { tag_card0 = 0, tag_shortcut0 = max_cards };

    struct Card {
        spool::Look look {}; ///< sans couleur : emplacement vide
        std::array<char, 8> material {}; ///< « PLA », « - » sans bobine
        std::array<char, 16> state {}; ///< le reste « ~523 g », ou la couleur « blanc » (« Chargé » et « Vide » : la page)
        style::Tone tone = style::Tone::neutral; ///< accent : chargée ; warning : bientôt vide
        bool loaded = false;
        bool enabled = false; ///< utilisable : sinon éteinte (MMU qui démarre, emplacement inutilisable)
        bool operator==(const Card &) const = default;
    };

    struct Shortcut {
        const img::Resource *icon = nullptr;
        const Color *tile = &style::tile; ///< le jeton de la teinte, lu au dessin
        ui::Text title {}, subtitle {};
        bool enabled = true;
        bool opens = false; ///< ouvre un écran : le chevron à droite (pas de sous-titre)
    };

    ui::Chrome chrome {}; ///< chrome.focus : la cible ciblée (Tag)
    std::array<Card, max_cards> cards {};
    uint8_t tools = 1; ///< cartes montrées (1 à max_cards)
    std::array<Shortcut, max_shortcuts> shortcuts {};
    uint8_t shortcut_count = 0;
    ui::Text help {}; ///< choix d'une bobine : l'aide d'une ligne en haut ; vide : l'étagère de l'Atelier
    const SpoolPair *pair = nullptr; ///< choix pour un outil du fichier : ce qu'il demande et sa bobine, en bas
};

namespace shelf {

    /// Les raccourcis : deux rangées de tuiles de h_button en bas de la page
    inline constexpr Rect16 shortcuts = layout::bottom(style::page, 2 * style::h_button + style::gap);
    /// L'aide du choix d'une bobine, une ligne en haut de la page
    inline constexpr Rect16 help = layout::top(style::page, style::line_h(style::font_body));
    /// Les cartes : au-dessus des raccourcis ; sous l'aide dans le choix d'une bobine (même hauteur)
    constexpr Rect16 cards(bool pick) {
        const Rect16 r = layout::above(style::page, shortcuts.Height());
        return pick ? Rect16(r.Left(), layout::below(style::page, help.Height()).Top(), r.Width(), r.Height()) : r;
    }
    /// La place de la carte i sur tools (une ou deux rangées) : cible ; le corps y est remonté s'il est chargé (card)
    constexpr Rect16 slot(bool pick, uint8_t tools, uint8_t i) {
        return layout::spool_cell(cards(pick), tools, style::gap, i < tools ? i : 0);
    }
    /// Le corps de la carte dans sa place : en bas, ou remonté de ring + line_w si la bobine est chargée
    constexpr Rect16 card(Rect16 slot, bool loaded) {
        constexpr int16_t lift = style::ring + style::line_w;
        return Rect16(slot.Left(), slot.Top() + (loaded ? 0 : lift), slot.Width(), slot.Height() - lift);
    }
    /// Choix pour un outil du fichier : les titres et la paire, sous les cartes
    constexpr Rect16 pair() {
        return layout::bottom(style::page, style::h_button);
    }
    constexpr Rect16 pair_titles() {
        return layout::bottom(layout::above(style::page, style::h_button, style::gap_s), style::line_h(style::font_body));
    }
    static_assert(pair_titles().Top() >= cards(true).Top() + cards(true).Height(), "sous les cartes");
    constexpr Rect16 shortcut(uint8_t i) {
        return layout::cell(shortcuts, 3, 2, i);
    }

} // namespace shelf

/// Le contenu : le fond, l'aide (choix d'une bobine), les cartes, les raccourcis (l'en-tête et les onglets sont des
/// fenêtres de l'écran)
void draw_shelf(ui::Canvas &c, const ShelfModel &m);

} // namespace od3d
