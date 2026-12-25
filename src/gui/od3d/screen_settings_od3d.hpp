/// @file
/// OneDrop3D (interface G) : l'onglet Réglages en blocs (demande du 08/12 : « refais complètement tous les paramètres,
/// l'entièreté de l'organisation […] des blocs pour les paramètres, donc il faut des titres courts »).
/// - L'onglet est une grille de 12 blocs (ScreenSettings) de la taille des cartes Fichiers et Contrôle de l'accueil :
///   une icône, un titre d'un ou deux mots, une petite valeur d'état (thème, réseau, calibrations à faire…). Il est
///   dessiné par le moteur par bandes (page_settings_od3d.hpp, T102) : la page arrive d'un seul flux.
/// - Un bloc ouvre une liste G : les éléments de Prusa (MI_*) et les nôtres, avec leur logique, rangés par sujet.
///   Quand un menu de Prusa forme déjà un sujet (Matériel, Réseau, Langue, Système, Infos), le bloc l'ouvre tel quel :
///   il suit Prusa à chaque version.
/// - Rien n'est retiré : utils/od3d/inventaire_reglages.txt liste tout ce que l'onglet atteint, vérifié en CI.
/// L'arbre complet et la règle pour ranger un nouveau réglage : doc/od3d/REGLAGES.md.
#pragma once

#include "layout_od3d.hpp"
#include "menu_od3d.hpp"
#include "menu_items_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "page_settings_od3d.hpp"
#include "screen_boot_sounds_od3d.hpp"
#include "screen_demo_od3d.hpp"
#include "screen_filament_presets_od3d.hpp"
#include "screen_menu_od3d.hpp"
#include "screen_sleep_od3d.hpp"
#include <option/has_nozzle_cleaner_lite.h>
#if HAS_NOZZLE_CLEANER_LITE()
    #include "screen_wiper_od3d.hpp"
#endif
#include "widgets_od3d.hpp"
#include "screen_plate_od3d.hpp"

#include <array>
#include <utility>
#include <basic_screen_menu.hpp>
#include <MItem_filament.hpp>
#include <MItem_menus.hpp>
#include <MItem_mmu.hpp>
#include <MItem_tools.hpp>
#include <sound_enum.hpp>
#include <gui/menu_item/specific/menu_items_xbuddy_extension.hpp>
#include <screen/openprinttag/screen_opt_settings.hpp>
#include <screen_menu_footer_settings.hpp>
#include <option/has_anfc.h>
#include <option/has_leds.h>
#include <option/has_light_dimming.h>
#include <option/has_loadcell.h>
#include <option/has_mmu2.h>
#include <option/has_od3d_stylo.h>
#include <option/has_tool_mapping.h>
#include <option/has_touch.h>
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

#if HAS_OD3D_STYLO()
/// Réglages › Impression › « Porte-stylo monté » (19/12) : sa masse change l'input shaper, qui a ses valeurs avec et sans lui.
/// Le mode stylo le met à jour tout seul ; à régler ici quand on le monte ou le retire en dehors
class MI_PEN_HOLDER final : public WI_ICON_SWITCH_OFF_ON_t {
public:
    MI_PEN_HOLDER();
    void OnChange(size_t) override;
};

/// Réglages › Impression › « Impressions 3D avec le porte-stylo » (B1, 13/12) : Non, une impression 3D est refusée tant
/// que le porte-stylo est déclaré monté (STY-10) ; Oui au départ (la pièce de l'utilisateur ne touche plus à droite)
class MI_PEN_HOLDER_3D final : public WI_ICON_SWITCH_OFF_ON_t {
public:
    MI_PEN_HOLDER_3D();
    void OnChange(size_t) override;
};
#endif

#if HAS_OD3D_STYLO()
/// Réglages › Impression › « Limites de vitesse » (T228) : 3 niveaux (speed_limits_od3d.hpp)
class MI_SPEED_LIMITS final : public MenuItemSelectMenu {
public:
    MI_SPEED_LIMITS();
    int item_count() const override;
    string_view_utf8 build_item_text(int index, StringViewUtf8ParamBase &params) const override;

protected:
    bool on_item_selected(const OnItemSelectedArgs &args) override;
};
#endif

/// Impression : au départ (le plateau posé, l'absorption, le maillage), pendant l'impression (la buse, les réactions),
/// puis les fonctions de Prusa dans son propre menu (il le suit à chaque version, sans fichier Prusa touché).
/// Titres de section (MI_SECTION, 08/12 au soir) : même forme pour toutes les listes ouvertes par un bloc.
class ScreenSetPrinting final : public BasicScreenMenu<MI_SECTION<N_("At start")>, MI_PLATE_SETTINGS, MI_HEAT_SOAK_BED, MI_HEAT_SOAK_NOZZLE,
#if OD3D_MESH_MEMORY()
                                    MI_MESH_REUSE, MI_MESH_REDO,
#endif
#if HAS_OD3D_STYLO()
                                    MI_PEN_HOLDER, MI_PEN_HOLDER_3D,
#endif
                                    MI_SECTION<N_("While printing")>,
#if !HAS_INDX()
                                    MI_NOZZLE_TEMPERATURE,
#endif
                                    MI_FAN_LEAD, MI_CLEAN_RESUME,
#if HAS_NOZZLE_CLEANER_LITE()
                                    MI_WIPER,
#endif
#if HAS_LOADCELL() && HAS_MMU2()
                                    MI_COLLISION,
#endif
#if HAS_OD3D_STYLO()
                                    MI_SECTION<N_("Unlock the printer")>, MI_SPEED_LIMITS,
#endif
                                    MI_SECTION<N_("Prusa functions")>, MI_PRINTER_FUNCTIONS> {
public:
    ScreenSetPrinting();

protected:
    /// REGL-21 : « Porte-stylo monté » éteint pendant une impression, rallumé à sa fin
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void lock();
};

/// Filament : les matières (préréglages, OpenPrintTag), puis le chargement (capteurs, préchauffage, couleur demandée)
class ScreenSetFilament final : public BasicScreenMenu<MI_SECTION<N_("Materials")>, MI_FILAMENT_PRESETS,
#if HAS_ANFC() // OpenPrintTag : pas sur l'INDX (comme le menu de Prusa)
                                    buddy::openprinttag::MI_OPT_SETTINGS,
#endif
                                    MI_SECTION<N_("Loading and sensors")>, MI_FILAMENT_SENSORS, MI_FILAMENT_CHANGE_PREHEAT_ALL, MI_ASK_COLOR_ON_LOAD> {
public:
    ScreenSetFilament();
};

#if HAS_MMU2()
/// MMU : son fonctionnement (l'activer, le coupe-filament, le relais de bobine, la répartition des outils), puis son
/// matériel (réglages du MMU, flash par l'USB, chargeur de démarrage)
class ScreenSetMMU final : public BasicScreenMenu<MI_SECTION<N_("Operation")>, MI_MMU_ENABLE, MI_MMU_CUTTER,
    #if HAS_LOADCELL()
                               MI_SPOOL_JOIN_SLOTS,
    #endif
    #if HAS_TOOL_MAPPING()
                               MI_TOOL_MAPPING_PRESET,
    #endif
                               MI_SECTION<N_("Hardware")>, MI_HW_MMU, MI_MMU_USB, MI_MMU_USB_FRONT, MI_MMU_BOOTLOADER_RESULT> {
public:
    ScreenSetMMU();

protected:
    /// UI-32 : « MMU » (M709 S0) et le matériel du MMU éteints pendant une impression
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void lock();
};
#endif

/// Chambre : l'air (filtration, pièce refroidie après l'impression, climat : consignes par matière), puis les lumières et la caméra
class ScreenSetChamber final : public BasicScreenMenu<MI_SECTION<N_("Air")>, MI_CHAMBER_FILTRATION, MI_PART_COOLING, MI_CHAMBER_CLIMATE,
                                   MI_SECTION<N_("Lights and camera")>, MI_LIGHTS, MI_CAM_USB_PWR> {
public:
    ScreenSetChamber();
};

/// Réglages › Écran › « Animations » : coupées, tout est posé d'un coup (motion_od3d.hpp)
class MI_ANIMATIONS final : public WI_ICON_SWITCH_OFF_ON_t {
public:
    MI_ANIMATIONS();

protected:
    void OnChange(size_t) override;
};

/// Écran : l'apparence (thème, luminosité, aussi dans Chambre › Lumières), l'utilisation (veille, affichage, toucher),
/// puis l'image de démarrage (rangée sous Son jusqu'au 08/12 au soir ; boot_image_od3d.hpp). Plus de « Pied de page »
/// (T95, demande du 08/12) : nos écrans ne l'affichent pas ; ni « Print Progress Screen » ni « Sort Files » (PAGES-9) :
/// seuls les écrans de Prusa que les nôtres remplacent les lisaient
class ScreenSetDisplay final : public BasicScreenMenu<MI_SECTION<N_("Appearance")>, MI_THEME, MI_ANIMATIONS,
#if HAS_LEDS()
                                   MI_LCD_BRIGHTNESS,
#endif
#if HAS_LIGHT_DIMMING()
                                   MI_LIGHTS_DIMMING_MODE, MI_LCD_DIMMING_ENABLE, // REG-7 : la gradation de l'écran dépend de celle des lumières, donc sous elle
#endif
                                   MI_SECTION<N_("Use")>, MI_SLEEP, MI_TIMEOUT,
#if HAS_TOUCH()
                                   MI_ENABLE_TOUCH,
#endif
                                   MI_SECTION<N_("Startup image")>, MI_NOTE<N_("Prepare OD3D_IMG.QOI with image-demarrage.html,\nthen copy it to the USB drive root.")>,
                                   MI_BOOT_IMAGE_IMPORT, MI_BOOT_IMAGE_PREVIEW, MI_BOOT_IMAGE_RESET> {
public:
    ScreenSetDisplay();
};

/// Bandeau de la page Son en mode Silencieux
using MI_NOTE_SILENT = MI_NOTE<N_("Silent mode also mutes\nthe interface sounds."), MI_SECTION_BASE::Kind::warning>;

/// Son, d'un seul niveau (retour du 08/12 au soir : « le sound design n'est pas clair ») : les alertes de l'imprimante
/// (mode sonore de Prusa, ce qu'il fait écrit dessous ; son volume seulement sur les écrans ST7789, comme chez Prusa),
/// les sons de l'interface, puis chaque son à écouter. En mode Silencieux, un bandeau en haut : il coupe aussi nos sons.
class ScreenSetSound final : public BasicScreenMenu<MI_NOTE_SILENT,
                                 MI_SECTION<N_("Printer alerts")>, MI_SOUND_MODE, MI_NOTE_SOUND_MODE,
#if HAS_ST7789_DISPLAY()
                                 MI_SOUND_VOLUME,
#endif
                                 MI_SECTION<N_("Interface")>, MI_UI_SOUNDS, MI_TOUCH_CLICK,
                                 MI_SECTION<N_("Listen to the sounds")>, MI_LISTEN<ui_sounds::Cue::boot>, MI_LISTEN<ui_sounds::Cue::confirm>,
                                 MI_LISTEN<ui_sounds::Cue::back>, MI_LISTEN<ui_sounds::Cue::error>, MI_LISTEN<ui_sounds::Cue::alert>,
                                 MI_LISTEN<ui_sounds::Cue::print_done>, MI_LISTEN<ui_sounds::Cue::calib_done>> {
public:
    ScreenSetSound();

protected:
    /// Le mode sonore a changé (son menu de choix vient de se fermer) : l'écran est refait, avec la phrase et le bandeau
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    SoundMode shown_mode;
};

/// Système › Diagnostic : journaux et rapports pour le support, puis les réglages et mesures de l'écran
class ScreenDiagnostics final : public BasicScreenMenu<MI_SECTION<N_("Logs and reports")>, MI_SAVE_DUMP, MI_LOG_TO_TXT, MI_DEVHASH_IN_QR, MI_METRICS_SETTINGS,
                                    MI_SECTION<N_("Screen")>, MI_DISPLAY_BAUDRATE,
#if HAS_TOUCH()
                                    TOUCH_SIG_WORKAROUND,
#endif
                                    MI_UI_MEASURE, MI_ENGINE_DEMO> {
public:
    ScreenDiagnostics();
};

/// L'onglet Réglages : la grille des blocs (page_settings_od3d.hpp), une cible (ui::Zone) par bloc. La molette va d'un
/// bloc à l'autre, puis à l'en-tête et aux onglets ; l'appui long ouvre les réglages expérimentaux de Prusa, comme dans
/// son menu Réglages. Les valeurs d'état sont lues à la construction.
class ScreenSettings final : public ui::PageScreen {
public:
    ScreenSettings();

    /// Les blocs de cette imprimante (sans MMU : 11)
    static size_t block_count();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenSettings(std::index_sequence<I...>);

    void lock(); ///< revue de UI-32 : Matériel et Système éteints pendant une impression
    void refresh_states(); ///< REGL-14 : les blocs Réseau et Système suivent la connexion et la recherche de mise à jour

    Header header;
    SettingsModel model;
    std::array<std::array<char, 24>, SettingsModel::max_blocks> states {}; ///< valeur d'état de chaque bloc (en RAM)
    ui::Zone zones[SettingsModel::max_blocks];
    TabBar tabs;
};

} // namespace od3d
