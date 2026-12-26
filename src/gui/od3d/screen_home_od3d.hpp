/// @file
/// OneDrop3D (F1, interface G) : l'accueil, écran de démarrage et bas de la pile (SPEC_G.md §3.1).
/// Bande des 5 bobines du MMU, dernier fichier avec sa vignette et « Imprimer », cartes Fichiers,
/// Températures et Contrôle. Il reprend ce que faisait l'accueil Prusa (screen_home_data_t) : clé USB,
/// impression en un clic, .ini du Wi-Fi, NFC, état du MMU.
/// Dessiné par le moteur par bandes (page_home_od3d.hpp, T103) : la page arrive d'un seul flux, la vignette du dernier
/// fichier se peint ensuite sur sa case.
#pragma once

#include <option/has_mmu2.h>

#include "page_home_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "thumb_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <media_state.hpp>
#include <optional>
#include <tool_index.hpp>
#include <utility>
#include <option/has_nfc.h>

#if HAS_NFC()
    #include <nfc.hpp>
#endif

namespace od3d {

/// Aussi sous les questions posées au démarrage (PseudoScreenCallback)
class ScreenHome : public ui::PageScreen {
public:
    ScreenHome();
    ~ScreenHome();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    ScreenHome(std::index_sequence<I...>, uint8_t tools);

    void refresh_file();
    bool file_stale() const; ///< la clé a changé depuis sa dernière lecture (autre clé, retirée, fichier envoyé ou effacé)
    void update_spools(bool all = false);
    void update_temps();
    void update_control(); ///< UI-49 : « Contrôle » éteint pendant une impression
    void follow_print(); ///< PAGES-7 : la carte du fichier montre l'impression en cours
    void loop();
    void update_facts(); ///< durée et poids du dernier fichier
    void show_usb();
    void update_print(); ///< « Imprimer », « Parcourir » ou « Voir » : actif ou non
    void show_image(); ///< celle du dernier fichier, ou à préparer
#if HAS_NFC()
    void update_nfc_state();
#endif

    Header header;
    HomeModel model;
    ui::Zone spools[VirtualToolIndex::count]; ///< une par outil possible ; celles des outils absents sont cachées
#if HAS_MMU2()
    ui::Zone mmu; ///< l'étagère ; INDX : la bande entière aux têtes (IG-08), l'étagère par l'onglet Atelier
#endif
    ui::WideZone print; ///< « Imprimer » : le bouton pour la molette, toute la carte du fichier pour le doigt
    ui::Zone files;
    ui::Zone temps;
    ui::Zone control;
    Thumb thumb; ///< l'image du dernier fichier, dans sa case (home_image)
    TabBar tabs;

    std::array<Slot, VirtualToolIndex::count> slots {}; ///< ce que montrent les bobines
    bool usb_inserted;
    bool event_in_progress = false;
    MediaState_t media_event = MediaState_t::unknown;
    static bool usb_was_already_inserted; ///< une clé a déjà été vue depuis le démarrage
    static bool need_check_wifi_credentials;
    // La clé à sa dernière lecture : le dossier n'est relu que s'ils changent
    static uint32_t scanned_list; ///< file_list::version() montrée

#if HAS_NFC()
    std::optional<nfc::SharedEnabler> nfc_enable { std::in_place };
#endif
};

} // namespace od3d
