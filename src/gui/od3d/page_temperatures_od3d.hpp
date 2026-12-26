/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.10, fiche T106) : l'aperçu des températures en page. Trois cartes
/// de chauffe (buse, plateau, chambre : valeur, cible, état, courbe de la dernière minute avec la cible en trait plein),
/// trois valeurs (ventilateur, ventilateurs de la chambre, filtration), trois actions (Préchauffer, Préréglages,
/// Refroidir). L'écran (screen_temperatures_od3d.hpp) remplit le modèle et pose une cible (ui::Zone) par élément.
#pragma once

#include "layout_od3d.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>
#include <img_resources.hpp>

namespace od3d {

struct TemperaturesModel {
    /// Dans l'ordre de la molette
    enum Tag : uint8_t { tag_nozzle,
        tag_bed,
        tag_chamber,
        tag_fan,
        tag_chamber_fans,
        tag_filtration,
        tag_preheat,
        tag_presets,
        tag_cooldown,
        tag_count };
    static constexpr uint8_t samples = 30; ///< une mesure toutes les 2 s : la dernière minute

    struct Heater {
        std::array<char, 8> value {}; ///< « 230° », « --° »
        std::array<char, 32> target {}; ///< « cible 230°C », « à l'arrêt », « sans cible »
        ui::Text state {}; ///< « stable », « chauffe », « refroidit », « refroidissement lent » ; vide : rien
        style::Tone state_tone = style::Tone::neutral; ///< accent : chauffe ou refroidit
        int16_t target_c = 0; ///< la ligne de cible de la courbe ; 0 : sans
        std::array<int16_t, samples> history {}; ///< °C, négatif : pas de mesure
        bool enabled = true; ///< chambre : grisée quand sa cible n'agit pas
    };
    struct Fan {
        ui::Text value {}; ///< « 50 % » (tampon percent) ou « Auto » ; filtration : « Auto » ou « Non », et l'interrupteur
        std::array<char, 8> percent {};
        ui::Accessory accessory = ui::Accessory::none;
        bool enabled = true;
    };

    ui::Chrome chrome = ui::no_chrome; ///< chrome.focus : l'élément ciblé (Tag)
    std::array<Heater, 3> heaters {};
    std::array<Fan, 3> fans {};
    bool idle = true; ///< pas d'impression : Préchauffer et Refroidir actifs
};

namespace temps {

    // Trois colonnes égales, comme les raccourcis de l'atelier et les blocs de l'impression, tout à gap_s
    inline constexpr Rect16 actions = layout::bottom(style::page, style::h_button);
    /// L'icône et l'étiquette, puis la valeur : pad_s au-dessus de l'icône, autant sous les chiffres et un peu plus
    inline constexpr Rect16 fans = layout::bottom(layout::above(style::page, style::h_button, style::gap_s), style::h_key);
    inline constexpr Rect16 heaters = layout::above(layout::above(style::page, style::h_button, style::gap_s), style::h_key, style::gap_s);

    constexpr Rect16 heater(uint8_t i) {
        return layout::column(heaters, 3, i, style::gap_s);
    }
    constexpr Rect16 fan(uint8_t i) {
        return layout::column(fans, 3, i, style::gap_s);
    }
    /// Préchauffer (l'action principale), Préréglages, Refroidir
    constexpr Rect16 action(uint8_t i) {
        return layout::column(actions, 3, i, style::gap_s);
    }
    /// La courbe de la dernière minute, en bas de la carte
    constexpr Rect16 graph(uint8_t i) {
        return layout::bottom(layout::inset(heater(i), style::pad), style::h_chip);
    }
    /// Corps de l'élément tag
    constexpr Rect16 body(uint8_t tag) {
        using M = TemperaturesModel;
        return tag < M::tag_fan ? heater(tag) : tag < M::tag_preheat ? fan(tag - M::tag_fan)
                                                                     : action(tag - M::tag_preheat);
    }

} // namespace temps

void draw_temperatures(ui::Canvas &c, const TemperaturesModel &m);

} // namespace od3d
