/// @file
/// OneDrop3D (interface G) : groupes des réglages de Prusa (retour du 22/11, « clarifier les menus de Prusa »).
/// Les éléments restent ceux de Prusa (MI_*), avec leur logique ; seul leur rangement change :
/// - « Impression » : absorption de chaleur du plateau et de la buse (à nous, 08/12), détection de filament coincé, fin
///   de filament, ventilateurs, G-code, rétraction, mode furtif ;
/// - « Filament et MMU » : capteurs de filament, MMU, coupe-filament, OpenPrintTag ;
/// - « Chambre » : filtration, lumières, caméra ;
/// - Système › « Diagnostic » : vidage mémoire, journal, empreinte dans le QR, métriques, vitesse et correctif de
///   l'écran (outils de support, sortis de Système, Réseau et Interface).
/// Menus de Prusa dessinés en style G (menu_od3d) : doigt et molette ; aucun windowEvent redéfini.
#pragma once

#include "menu_items_od3d.hpp"

#include <basic_screen_menu.hpp>
#include <MItem_crash.hpp>
#include <MItem_menus.hpp>
#include <MItem_mmu.hpp>
#include <MItem_tools.hpp>
#include <gui/menu_item/specific/menu_items_auto_retract.hpp>
#include <gui/menu_item/specific/menu_items_xbuddy_extension.hpp>
#include <screen/openprinttag/screen_opt_settings.hpp>
#include <screen/toolhead/screen_toolhead_settings.hpp>
#include <option/has_anfc.h>
#include <option/has_indx.h>
#include <option/has_mmu2.h>
#include <option/has_switchable_auto_retract.h>
#include <option/has_touch.h>
#include <option/has_wastebin_fill_tracking.h>
#if HAS_TOUCH()
    #include <MItem_touch.hpp>
#endif

namespace od3d {

/// Réglages › Impression › « Absorption plateau » (08/12) : `G29 G` et la stabilisation de M190 (heat_soak_od3d.hpp)
class MI_HEAT_SOAK_BED final : public WI_ICON_SWITCH_OFF_ON_t {
public:
    MI_HEAT_SOAK_BED();
    void OnChange(size_t) override;
};

/// Réglages › Impression › « Stabilisation buse » (08/12) : les 5 s de stabilisation de M109 (heat_soak_od3d.hpp)
class MI_HEAT_SOAK_NOZZLE final : public WI_ICON_SWITCH_OFF_ON_t {
public:
    MI_HEAT_SOAK_NOZZLE();
    void OnChange(size_t) override;
};

// INDX : ni détection du filament coincé de Prusa, ni rétraction automatique réglable, ni MMU (comme ses menus)
class ScreenSetPrinting final : public BasicScreenMenu<MI_HEAT_SOAK_BED, MI_HEAT_SOAK_NOZZLE,
#if !HAS_INDX()
                                    MI_STUCK_FILAMENT_DETECTION,
#endif
                                    MI_GCODE_INTERRUPTS, MI_CRASH_DETECTION, MI_FAN_CHECK, MI_GCODE_VERIFY,
#if HAS_WASTEBIN_FILL_TRACKING() // INDX : le nettoyeur de buse, à sa place chez Prusa (revue INDX du 26/11)
                                    MI_WASTEBIN,
#endif
#if HAS_SWITCHABLE_AUTO_RETRACT()
                                    MI_AUTO_RETRACT_ENABLE,
#endif
                                    MI_STEALTH_MODE> {
public:
    ScreenSetPrinting();
};

class ScreenSetFilament final : public BasicScreenMenu<MI_FILAMENT_SENSORS
#if HAS_MMU2()
                                    ,
                                    MI_MMU_ENABLE, MI_MMU_BOOTLOADER_RESULT, MI_MMU_CUTTER
#endif
#if HAS_ANFC() // OpenPrintTag : pas sur l'INDX (comme le menu de Prusa)
                                    ,
                                    buddy::openprinttag::MI_OPT_SETTINGS
#endif
                                    > {
public:
    ScreenSetFilament();
};

class ScreenSetChamber final : public BasicScreenMenu<MI_CHAMBER_FILTRATION, MI_LIGHTS, MI_CAM_USB_PWR> {
public:
    ScreenSetChamber();
};

class ScreenDiagnostics final : public BasicScreenMenu<MI_SAVE_DUMP, MI_LOG_TO_TXT, MI_DEVHASH_IN_QR, MI_METRICS_SETTINGS, MI_DISPLAY_BAUDRATE
#if HAS_TOUCH()
                                    ,
                                    TOUCH_SIG_WORKAROUND
#endif
                                    > {
public:
    ScreenDiagnostics();
};

} // namespace od3d
