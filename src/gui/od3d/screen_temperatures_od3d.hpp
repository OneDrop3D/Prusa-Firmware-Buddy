/// @file
/// OneDrop3D (F1, interface G) : aperçu des températures (SPEC_G.md §3.15). Buse, plateau et chambre (actuelle, cible,
/// état, courbe de la dernière minute), ventilateur, ventilateurs de la chambre, filtration ; Préchauffer (M1700 de
/// Prusa), Préréglages (filaments de Prusa, chambre comprise) et Refroidir (cibles à 0, comme Prusa).
/// Les cibles se changent dans l'éditeur de valeur, aux limites de Prusa.
#pragma once

#include "page_screen_od3d.hpp"
#include "page_temperatures_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <utility>

namespace od3d {

/// Bouton à texte, icône facultative, grisé quand il est désactivé
class TextButton : public Card {
public:
    TextButton(window_t *parent, Rect16 body, Action action, const string_view_utf8 &label, const img::Resource *icon, Color body_color, Color fg);

    /// Active ou grise, et redessine s'il change ; le bouton orange devient gris (orange inactif, il tromperait)
    void enable(bool set);

protected:
    void draw_content(Rect16 body) override;

private:
    string_view_utf8 label;
    const img::Resource *icon;
    Color fg;
};

/// Dessiné par sa page (page_temperatures_od3d.hpp, T106) : une cible (ui::Zone) par carte, par ventilateur et par
/// bouton
class ScreenTemperatures final : public ui::PageScreen {
public:
    ScreenTemperatures();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenTemperatures(std::index_sequence<I...>);

    /// Relit les mesures ; ce qui change est repeint. first : tout remplir, sans rien marquer
    void update(bool first = false);
    void enable(uint8_t tag, bool on); ///< la cible tag et son élément

    struct Reading {
        int16_t current = -1; ///< négatif : pas de mesure
        int16_t target = 0; ///< 0 : pas de cible (chauffe arrêtée, chambre sans limite)
        bool slow = false; ///< plateau : descente douce de la chambre en cours (F29)
        bool operator==(const Reading &) const = default;
    };

    Header header;
    TemperaturesModel model;
    ui::Zone zones[TemperaturesModel::tag_count];
    TabBar tabs;

    std::array<Reading, 3> readings {};
    std::array<int16_t, 3> fan_values {};
    uint32_t last_sample_ms = 0;
};

} // namespace od3d
