/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.5, fiche T101) : la page d'essai du moteur par bandes, ouverte
/// par Réglages › Système › Diagnostic › « Essai de l'affichage ». Elle montre les 7 pages de référence
/// (page_demo_od3d.hpp) dessinées par le moteur sur l'écran réel et mesure chaque dessin sur la machine.
/// - Crans 1 à 7 (molette, ou un toucher : le cran suivant) : Accueil, Imprimer, Impression, Réglages, liste,
///   calibration, Atelier ; un dessin complet chacun.
/// - Cran 8 : 20 dessins complets de la page Réglages à la suite (un par tour de la boucle de l'interface : rien n'est
///   bloqué), puis le minimum, la médiane et le maximum ; une ligne « b » de plus dans OD3D_UI.CSV (perf::note_bench).
/// - Cran 9 : la calibration, son anneau tourne et une valeur change toutes les 100 ms (redessins partiels).
/// - Clic de la molette : une feuille (ui::Sheet) sur la page, qui redit la mesure ; appui long, balayage, toucher
///   au-dessus ou « Fermer » la ferment.
/// - Appui long, balayage ou la flèche : retour.
/// La mesure s'écrit à la place du titre de l'en-tête, en deux lignes : « 98 ms (DMA 61) » (le dessin entier, dont
/// l'attente de la fin des envois : le reste est le calcul des bandes), puis « 1 fen., tas 54 Ko » (fenêtres de l'écran,
/// tas libre) ou « Lent, tas 12 Ko » (pas de place au tas pour le Frame). Elle est repeinte dans le même dessin : chaque
/// changement de page fait une seule ligne de OD3D_UI.CSV (draw_us, windows, dma_wait_us, bytes). B7 la retire.
#pragma once

#include "menu_items_od3d.hpp"
#include "page_demo_od3d.hpp"
#include "page_screen_od3d.hpp"

#include <array>
#include <cstdint>
#include <i_window_menu_item.hpp>

namespace od3d {

class ScreenEngineDemo final : public ui::PageScreen { // style: en-tête et onglets peints par les pages d'essai elles-mêmes (ui::header, ui::tab_bar) : Header et TabBar passent au moteur avec B4
public:
    ScreenEngineDemo();

    static constexpr uint8_t pages = 7; ///< crans 0 à 6
    static constexpr uint8_t bench = pages; ///< cran des 20 dessins
    static constexpr uint8_t animation = pages + 1; ///< cran des redessins partiels
    static constexpr uint8_t steps = pages + 2;
    static constexpr uint8_t bench_draws = 20;

protected:
    void draw() override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void show(uint8_t step);
    template <class Model>
    void set(Model &slot, Model (*build)(), ui::Paint page);
    void loop();
    void open_sheet();

    /// Le modèle de la page montrée ; ils commencent tous par leur ui::Chrome
    union Models {
        Models() {}
        demo::HomeModel home;
        demo::FilesModel files;
        demo::PrintModel print;
        demo::SettingsModel settings;
        demo::ListModel list;
        demo::CalibrationModel calibration;
        demo::WorkshopModel workshop;
    } models;
    ui::Chrome *shown = nullptr; ///< le Chrome du modèle montré : la mesure va dans son alerte (notice)
    ui::Zone content; ///< tout le contenu : un toucher passe au cran suivant
    ui::Zone back; ///< la flèche de l'en-tête
    uint8_t step = 0;
    uint8_t bench_done = 0;
    uint32_t bench_start_ms = 0;
    std::array<uint32_t, bench_draws> bench_us {};
    std::array<uint32_t, bench_draws> bench_wait_us {};
    uint32_t frames = 0; ///< images de l'animation
    std::array<char, 16> value {}; ///< la valeur qui change (cran 9)
};

/// Réglages › Système › Diagnostic › [Écran] « Essai de l'affichage »
class MI_ENGINE_DEMO final : public MenuLink {
public:
    MI_ENGINE_DEMO();
    void click(IWindowMenu &) override;
};

} // namespace od3d
