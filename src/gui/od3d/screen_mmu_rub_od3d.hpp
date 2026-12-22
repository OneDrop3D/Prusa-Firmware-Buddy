/// @file
/// OneDrop3D (T188) : écran « Test de frottement », ouvert depuis Atelier › Réglages du MMU (page_mmu_rub_od3d.hpp).
/// Avant : ce que fait le test, le nombre de cycles (10, 25, 50) et sa durée, « Démarrer » (choix de la bobine, puis
/// M2007 P<n> N<cycles>). Pendant : le cycle, la phase du MMU, le gros bouton « J'entends frotter » (sous la molette) et
/// « Annuler ». Après : le verdict et ses détails. Quitter l'écran laisse le test continuer : la pastille le montre et y
/// ramène.
#pragma once

#include "atelier_od3d.hpp"
#include "page_mmu_rub_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "widgets_od3d.hpp"

#include <cstdint>
#include <utility>
#include <WindowMenuItems.hpp>

namespace od3d {

class ScreenMmuRub final : public ui::PageScreen {
public:
    ScreenMmuRub();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenMmuRub(std::index_sequence<I...>);

    void update();
    void show(); ///< le modèle d'après le dernier état du test
    void show_cycles();
    void show_speed(); ///< « Vitesse MMU » : là seulement quand la note conseille d'y aller
    void enable(uint8_t tag, bool on, const char *reason = nullptr); ///< reason : pourquoi elle est éteinte (ui::Zone::enable)

    // Ordre de construction = ordre de la molette
    Header header;
    MmuRubModel model;
    ui::Zone zones[MmuRubModel::tag_count]; ///< J'entends frotter, Démarrer / Annuler, cycles, vitesse
    TabBar tabs;

    uint16_t shown_revision = 0xffff;
    bool shown_busy = false;
    bool shown_running = false;
    bool shown_stopping = false;
};

/// Atelier › Réglages du MMU : ouvre l'écran
class MI_MMU_RUB final : public IWindowMenuItem {
public:
    MI_MMU_RUB();
    void click(IWindowMenu &) override;
};

} // namespace od3d
