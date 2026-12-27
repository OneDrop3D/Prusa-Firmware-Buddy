/// @file
/// OneDrop3D (essai du 26/12) : le modèle de l'imprimante et ses pièces (page_printer_model_od3d.hpp), à la place de la liste
/// « Edition » de Prusa. Rien n'est enregistré avant « Appliquer ». Les courroies changent l'échelle de X et Y : l'imprimante
/// redémarre après le passage, comme avec le choix de Prusa, et l'assistant propose de refaire ce qui a été mesuré avec les
/// anciennes (calib_assistant::belts_changed).
#pragma once

#include <common/printer_variant/printer_variant.hpp>

#if HAS_PRINTER_VARIANT()

    #include "page_printer_model_od3d.hpp"
    #include "page_screen_od3d.hpp"
    #include "widgets_od3d.hpp"

    #include <feature/od3d/ui_sounds_od3d.hpp>
    #include <utility>

namespace od3d {

/// Le modèle des pièces montées : le premier qui les a toutes, même si l'une manque (« sans passer par la CORE One+ »)
PrinterVariant fitted_printer_variant();

class ScreenPrinterModel final : public ui::PageScreen {
public:
    ScreenPrinterModel();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenPrinterModel(std::index_sequence<I...>);

    void want(uint8_t parts); ///< ces pièces : elles s'allument ou s'éteignent l'une après l'autre
    void step(); ///< la suivante
    void apply();

    Header header;
    PrinterModelModel model;
    ui::Zone zones[PrinterModelModel::tag_count];
    TabBar tabs;
    const uint8_t stored; ///< pièces enregistrées
    uint8_t wanted;
    uint32_t step_ms = 0;
};

/// Le passage, en plein écran, en musique et en lumière : l'ancienne machine s'éteint, la nouvelle s'imprime, ses pièces neuves
/// s'enclenchent l'une après l'autre, elle est prête ; puis l'imprimante redémarre, ou revient au modèle
class ScreenPrinterPass final : public ui::PageScreen { // style: quelques secondes en plein écran, rien à toucher
public:
    ScreenPrinterPass();
    ~ScreenPrinterPass();

    static void open(uint8_t before, uint8_t after, bool restart);

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void go(Rect16 changed, ui_sounds::PassCue cue, uint8_t light, uint32_t light_ms); ///< le temps suivant : ce qui change, son son, sa lumière

    static inline uint8_t before = 0, after = 0;
    static inline bool restart = false;

    PrinterPassModel model;
    ui::Zone zone; ///< un cadre sans cible ignore la molette
    bool started = false; ///< elle est à l'écran
    uint32_t since_ms; ///< début du temps en cours
};

} // namespace od3d

#endif
