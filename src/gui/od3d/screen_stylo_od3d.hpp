/// @file
/// OneDrop3D : mode stylo, l'écran du guide (E1 à E12, refus R5 à R9, calages à la main et par le capteur, porte, poids
/// du stylo ; PLAN_2026-12-10_stylo.md §2, §6 et §9, fiche T129). Il montre l'étape de feature/od3d/stylo_od3d.hpp et
/// lui envoie les boutons et les pas ; Marlin fait les déplacements. Il s'ouvre et se ferme seul (stylo_gui::step,
/// boucle de l'interface). Dessiné par sa page (page_stylo_od3d.hpp).
#pragma once

#include <option/has_od3d_stylo.h>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <utils/color.hpp>

namespace od3d::stylo_gui {

/// L'écran Impression d'un fichier stylo (T129, partie 2) : ce qu'il montre à la place du filament et de « Live Z »
struct Printing {
    std::optional<Color> colour; ///< du stylo en cours (M2021 C)
    std::array<char, 40> pen {}; ///< « Stylo 1 sur 2 : Noir » ; vide avant le premier stylo
    float pressure = 0; ///< appui réglé pour ce stylo [mm], positif : plus appuyé
    bool less = false, more = false; ///< « Appui − », « Appui + » permis : le fichier trace, l'appui n'est pas en butée
};

} // namespace od3d::stylo_gui

#if HAS_OD3D_STYLO()

    #include "page_screen_od3d.hpp"
    #include "page_stylo_od3d.hpp"
    #include "widgets_od3d.hpp"

    #include <feature/od3d/stylo_od3d.hpp>

    #include <utility>

namespace od3d {

/// Une cible (ui::Zone) par bouton de la page, montrée ou cachée selon l'étape ; pas de retour : le guide décide quand
/// l'écran se ferme
class ScreenStylo final : public ui::PageScreen { // style: guide plein écran, sans onglets : on ne quitte pas un guide qui tient Marlin
public:
    ScreenStylo();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenStylo(std::index_sequence<I...>);

    void update();
    /// L'étape v : les textes ; nouvelle : aussi le schéma, les boutons, les cibles et le focus
    void show(const stylo::Vue &v, bool nouvelle);
    void show_moving(const stylo::Vue &v); ///< les touches grisées pendant un pas
    void show_settings(); ///< E6 : libellés du mode de calage et du seuil (F1b)
    void click(uint8_t tag);

    // Ordre de construction = ordre de la molette
    Header header;
    StyloModel model;
    ui::Zone zones[StyloModel::tag_count];

    std::array<char, 32> head {}; ///< titre de l'en-tête
    std::array<char, 160> title {}, text {};
    std::array<char, 16> force {}, z {};
    std::array<char, 24> threshold {};
    std::array<stylo::Demande, 2> foot_demand {}; ///< principal, second (le 3e bouton arrête l'impression)
    stylo::Vue shown {};
    uint32_t tick = 0; ///< quart de seconde de la dernière force et du dernier pas de la flèche
    uint32_t step_shown_ms = 0; ///< C5 : quand l'étape montrée a changé (les boutons du pied attendent foot_guard_ms)
    bool first = true;
};

} // namespace od3d

namespace od3d::stylo_gui {
/// Boucle de l'interface (gui.cpp) : ouvre l'écran quand le guide attend l'utilisateur, le ferme ensuite
void step();
bool is_open();
/// L'impression en cours est un fichier stylo : out rempli ; sinon false
bool printing(Printing &out);
/// « Appui » : sa feuille (éditeur de valeur, − et +, ± 0,5 mm par 0,05), appliqué pas à pas par les babysteps de Prusa,
/// remis comme avant si on annule
void open_pressure();
/// Le bandeau d'un fichier stylo : l'étape du guide en cours, ou « Tracé · stylo 2 sur 3 » ; false : rien à dire
bool band(std::span<char> out);
} // namespace od3d::stylo_gui

#else

namespace od3d::stylo_gui {
inline void step() {}
inline bool is_open() { return false; }
inline bool printing(Printing &) { return false; }
inline void open_pressure() {}
inline bool band(std::span<char>) { return false; }
} // namespace od3d::stylo_gui

#endif
