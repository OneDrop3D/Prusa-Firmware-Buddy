/// @file
/// OneDrop3D (N4) : écran « Vitesse de la poulie », ouvert depuis Atelier › Réglages du MMU (et par l'assistant de
/// calibration) : vitesse envoyée au MMU, celle de Prusa et le gain mesuré d'un changement d'outil ; paliers de M2002
/// en direct (durée de chaque cycle, passé ou non) ; « Lancer » (M2002 P<n>) avec la bobine choisie, « Valeur Prusa »
/// (M2002 R). Quitter l'écran laisse la mesure continuer : la pastille la montre.
///
/// OneDrop3D (F10 réduite) : pointe du filament de chaque emplacement dans Atelier › Infos du MMU (MI_TIP), alerte
/// si elle dérive (feature/od3d/tip_math_od3d.hpp).
#pragma once

#include "atelier_od3d.hpp" // d'autres fichiers le reçoivent par cet en-tête
#include "page_mmu_speed_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <cstdint>
#include <utility>
#include <WindowMenuItems.hpp>
#include <feature/od3d/mmu_speed_od3d.hpp>
#include <string_view_utf8.hpp>

namespace od3d {

/// Raison d'un résultat (N_, à traduire) ; nullptr sans raison (pas mesuré, en cours, enregistré) : écran et bilan de
/// l'assistant de calibration
const char *mmu_speed_result_text(mmu_speed::Result result);

/// Au gabarit « écran de mesure » (page_mmu_speed_od3d.hpp, T106) : la vitesse, les paliers, la note, le pied
class ScreenMmuSpeed final : public ui::PageScreen {
public:
    ScreenMmuSpeed();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenMmuSpeed(std::index_sequence<I...>);

    void update();
    void show_values(); ///< la vitesse et les paliers
    void show_info();
    void show_slot();
    void enable(uint8_t tag, bool on, const char *reason = nullptr); ///< reason : pourquoi elle est éteinte (ui::Zone::enable)
    void start();

    // Ordre de construction = ordre de la molette
    Header header;
    MmuSpeedModel model;
    ui::Zone zones[3]; ///< Lancer / Annuler, Emplacement, Valeur Prusa
    TabBar tabs;

    bool pending = false;
    uint16_t revision_at_request = 0;
    uint16_t shown_revision = 0xffff;
    bool shown_busy = false;
    mmu_speed::Saved shown_saved {};
};

/// Atelier › Réglages du MMU : ouvre l'écran, la vitesse actuelle en 2e ligne
class MI_MMU_SPEED final : public IWindowMenuItem {
public:
    MI_MMU_SPEED();
    void click(IWindowMenu &) override;

private:
    std::array<char, 64> text {};
};

/// Pointe du filament d'un emplacement (Atelier › Infos du MMU) : moyenne ± écart et nombre de changements, ou la
/// dérive (icône d'alerte)
class MI_TIP_SLOT : public IWindowMenuItem {
protected:
    explicit MI_TIP_SLOT(uint8_t slot);

private:
    std::array<char, 96> text {};
};

template <uint8_t slot>
class MI_TIP final : public MI_TIP_SLOT {
public:
    MI_TIP()
        : MI_TIP_SLOT(slot) {}
};

} // namespace od3d
