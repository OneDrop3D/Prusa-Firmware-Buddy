/// @file
/// OneDrop3D (F1, interface G) : l'étagère du MMU (SPEC_G.md §3.2), ses moteurs (§3.8), ses réglages et ses infos
/// (§4 : éléments des menus Prusa, dessinés en liste G par screen_menu.hpp).
#pragma once

#include "atelier_od3d.hpp"
#include "page_panels_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "page_shelf_od3d.hpp"

#include <basic_screen_menu.hpp>
#include <gui/menu_item/specific/menu_items_hw_mmu.hpp>
#include <gui/od3d/screen_menu_od3d.hpp>
#include <gui/od3d/screen_mmu_rub_od3d.hpp>
#include <gui/od3d/screen_mmu_speed_od3d.hpp>
#include <gui/od3d/screen_ptfe_od3d.hpp>
#include <MItem_mmu.hpp>
#include <option/has_mmu2.h>
#include <tool_index.hpp>
#include <array>
#include <utility>

namespace od3d {

/// Étagère de l'onglet Atelier, dessinée par sa page (page_shelf_od3d.hpp, T106) : une carte par outil lu à l'exécution
/// (MMU3 : 5 ; sans MMU : 1 ; INDX : 3 à 8, sur deux rangées au-delà de 5), puis les raccourcis (INDX, IG-03 : le menu
/// Filament de Prusa, Charger tout, Décharger tout, Changer tout). Une cible (ui::Zone) par carte et par raccourci.
class ScreenMMU final : public ui::PageScreen {
public:
    ScreenMMU();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenMMU(std::index_sequence<I...>);

    void update();
    void enable_shortcut(uint8_t i, bool on, const char *reason); ///< reason : pourquoi il est éteint (ui::Zone::enable)
    uint8_t loaded_card() const; ///< la bobine de la buse, celle que l'anneau montre ; model.tools : aucune (ou pas sûre)

    Header header;
    ShelfModel model;
#if HAS_MMU2()
    std::array<char, 24> unload_text {}; ///< sous « Décharger » : « Bobine 2 », la matière d'une seule bobine, « Buse vide »
    uint8_t named = UINT8_MAX; ///< la bobine que ce texte nomme (loaded_card) ; UINT8_MAX : pas encore écrit
#endif
    ui::Zone zones[ShelfModel::max_cards + ShelfModel::max_shortcuts]; ///< cartes, puis raccourcis
    uint32_t bare_ms; ///< depuis quand l'atelier est seul à l'écran : ouvert, ou découvert par une feuille
    TabBar tabs;
};

/// Rappel du choix d'une bobine : true, le choix se referme ; false, il reste ouvert (question refusée)
using SlotPick = bool (*)(uint8_t slot);

/// Ouvre le choix d'une bobine : titre, aide d'une ligne, une carte de l'étagère par outil (MMU3 : 5, sans MMU : 1,
/// INDX : ses têtes) ; molette et toucher, le clic choisit et appelle pick. focus : carte mise en avant à l'ouverture.
/// pair : pour un outil du fichier, ce qu'il demande et sa bobine, sous les cartes (vit tant que l'écran est ouvert)
void open_slot_pick(const string_view_utf8 &title, const string_view_utf8 &help, uint8_t focus, SlotPick pick, const SpoolPair *pair = nullptr);

/// Écran du choix d'une bobine (open_slot_pick) : la page de l'étagère, l'aide en haut, sans raccourcis
class ScreenSlotPick final : public ui::PageScreen {
public:
    ScreenSlotPick();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenSlotPick(std::index_sequence<I...>);

    Header header;
    ShelfModel model;
    ui::Zone zones[ShelfModel::max_cards];
    TabBar tabs;
};

/// Paramètres › « Bobines » (17/12) : pour chaque outil du fichier, la couleur demandée à côté de sa bobine, pendant toute
/// l'impression ; un clic change la bobine, du départ au premier chargement (spool_remap_od3d.hpp), ensuite dit pourquoi non
class ScreenSpoolMap final : public ui::PageScreen {
public:
    ScreenSpoolMap();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenSpoolMap(std::index_sequence<I...>);

    void update();

    Header header;
    SpoolMapModel model;
    std::array<uint8_t, SpoolMapModel::max> tools; ///< outils du fichier, un par ligne
    uint8_t count;
    ui::Zone zones[SpoolMapModel::max];
    TabBar tabs;
};

/// Moteurs du MMU au gabarit « trois panneaux » (page_panels_od3d.hpp, T106) : poulie, sélecteur, galet ; la position
/// réelle de chaque moteur en aspect « choisi »
class ScreenMMUMotors final : public ui::PageScreen {
public:
    ScreenMMUMotors();
    /// Relâche le galet serré depuis cet écran (BUG-1 : serré, son moteur reste à 530 mA) et arrête le nettoyage
    ~ScreenMMUMotors();

    static constexpr uint8_t cells = 15; ///< poulie 3, sélecteur 6, galet 6

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenMMUMotors(std::index_sequence<I...>);

    void update();
    void show();
    /// Emplacement des pas de 10 mm : celui du galet serré, sinon celui du sélecteur ; -1 sans emplacement
    int8_t pulley_slot() const;
    /// La case k (0 à cells - 1) et sa cible (éteinte par une impression : le toucher le dit) ; busy : grisée, cible gardée
    void enable(uint8_t k, bool on, bool busy = false);
    void restyle(uint8_t k, ui::Look look, ui::Text label); ///< aspect et libellé de la case k, repeinte s'ils changent
    void set_note(uint8_t panel, const string_view_utf8 &text); ///< note du panneau, repeinte si elle change

    Header header;
    PanelsModel model;
    std::array<std::array<char, 48>, PanelsModel::count> notes {};
    ui::Zone zones[cells];
    TabBar tabs;

    int8_t selector_at = -1; ///< position lue dans le MMU (0 à 4, 5 = parking), -1 inconnue
    int8_t idler_at = -1; ///< position lue dans le MMU (0 à 4 = serré, 5 = libre), -1 inconnue
    bool engaged_here = false; ///< galet serré par cet écran : à relâcher en partant ou après le délai
    int8_t engaged_slot = -1; ///< emplacement demandé (0 à 4)
    bool engaged_seen = false; ///< le galet a été vu sur cet emplacement (T188, relecture B3)
    uint32_t engaged_ms = 0; ///< moment de la dernière commande « serrer »
    int16_t seconds_left = -1; ///< compte à rebours affiché, -1 sans
    bool pulley_supported = false; ///< le firmware du MMU connecté a le registre 0x24 (F12)
    const char *blocked = nullptr; ///< pourquoi les moteurs sont gris et quoi faire (N_, dans la note de la poulie)
    uint32_t free_ms = 0; ///< dernier moment où l'imprimante était libre, ou en test du MMU (N1)
    bool cleaning = false; ///< « Nettoyer » envoyé par cet écran, pas encore arrêté
    uint32_t cleaning_ms = 0; ///< moment du lancement du nettoyage
    int16_t clean_left = -1; ///< secondes de nettoyage restantes affichées, -1 sans
};

/// Réglages du MMU (éléments Prusa, liste G) : MMU, coupe, mode furtif, longueur du tube et sa mesure automatique (F41,
/// même écran que Réglages › Matériel › MMU), vitesse de la poulie (N4), test de frottement (T188), relais de bobine,
/// mises à jour du MMU (par un ordinateur, par l'USB avant)
using ScreenMenuMMUSettingsBase = BasicScreenMenu<MI_SECTION<N_("Operation")>, MI_MMU_ENABLE, MI_MMU_CUTTER, MI_SPOOL_JOIN_SLOTS, MI_MMU_STEALTH_MODE,
    MI_SECTION<N_("Tube and speed")>, MI_MMU_FRONT_PTFE_LENGTH, MI_PTFE_AUTO, MI_MMU_SPEED, MI_MMU_RUB,
    MI_SECTION<N_("Update")>, MI_MMU_USB_FRONT, MI_MMU_USB>;

class ScreenMenuMMUSettings final : public ScreenMenuMMUSettingsBase {
public:
    ScreenMenuMMUSettings();

protected:
    /// UI-32 : « MMU » (M709 S0) et la longueur du tube éteints pendant une impression
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void lock();
};

/// Infos du MMU (éléments Prusa, liste G) : FINDA et échecs de chargement, puis la pointe du filament de chaque
/// emplacement (F10)
using ScreenMenuMMUInfoBase = BasicScreenMenu<MI_SECTION<N_("Sensor and failures")>, MI_INFO_FINDA, MI_MMU_LOAD_FAILS, MI_MMU_TOTAL_LOAD_FAILS, MI_MMU_GENERAL_FAILS, MI_MMU_TOTAL_GENERAL_FAILS,
    MI_SECTION<N_("Filament tips")>, MI_TIP<0>, MI_TIP<1>, MI_TIP<2>, MI_TIP<3>, MI_TIP<4>>;

class ScreenMenuMMUInfo final : public ScreenMenuMMUInfoBase {
public:
    ScreenMenuMMUInfo();
};

} // namespace od3d
