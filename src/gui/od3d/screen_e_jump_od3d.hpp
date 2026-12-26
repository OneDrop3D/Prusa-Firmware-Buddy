/// @file
/// OneDrop3D (M2000) : écran « Emplacement n · Accél. fil. », ouvert depuis Réglages › Fonctions OneDrop3D (sur
/// l'emplacement chargé), par l'assistant de calibration et par la pastille. Saut sûr gardé, accélération max du
/// filament qu'il donne avec le K de l'emplacement, accélération de ligne permise (estimée) ; barres des paliers en
/// direct (vert : sûr, jaune : douteux, rouge : calé), « Démarrer » / « Annuler », « Effacer ».
/// Dessiné en page (T107, page_calibrations_od3d.hpp : draw_e_jump), barres comprises.
#pragma once

#include "accelerometer_guide_od3d.hpp"
#include "atelier_od3d.hpp"

#include <array>
#include <feature/od3d/e_jump_od3d.hpp>

namespace od3d {

/// L'emplacement que l'accélération du filament ouvre : celui de la bobine dans la buse (M2000 l'exige), sinon fallback
/// (CALIB-16 : le menu et la tuile de l'assistant ouvrent le même)
uint8_t e_jump_slot(uint8_t fallback = 0);

class ScreenEJump final : public ui::PageScreen {
public:
    explicit ScreenEJump(uint8_t slot);

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void update();
    void show_values(); ///< valeurs et barres des paliers
    void show_note();
    void start();

    uint8_t slot;
    StringViewUtf8Parameters<4> title_params; ///< avant l'en-tête, qui garde le titre formaté
    Header header;
    EJumpModel model {};
    ui::Zone action;
    ui::Zone clear;
    TabBar tabs;

    std::array<std::array<char, 20>, 3> value_buf {};
    std::array<char, 20> range_buf {};
    std::array<char, 176> note_text {};
    bool pending = false; ///< M2000 envoyé, pas encore commencé
    uint16_t runs_at_request = 0;
    bool shown_running = false;
    bool shown_other = false; ///< measure_running() : la nôtre ou une autre (n° 111)
    bool shown_pending = false;
    e_jump::Status shown {};
    uint16_t shown_runs = 0;
    uint16_t shown_revision = 0xffff;
};

} // namespace od3d
