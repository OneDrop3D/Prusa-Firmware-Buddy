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
#include "thumbnail_od3d.hpp"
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

/// La vignette du dernier fichier : fenêtre directe posée sur la case de la carte (home_thumb). Gardée (en RAM ou en
/// flash externe), elle est prête : le flux de la page saute sa case et elle s'y peint d'une passe, à son tour (rien
/// n'est envoyé dessous avant elle). Sinon elle est lue sur la clé par bandes aux LOOP qui suivent, sur la case en aplat
/// que la page vient de peindre (jamais pendant une impression).
class HomeThumb : public ui::Direct {
public:
    explicit HomeThumb(ui::PageScreen *screen);
    ~HomeThumb();

    /// Le fichier de la carte a changé : la vignette sera relue
    void reset();

    /// LOOP : une bande de la vignette, une fois sa case peinte. Rend vrai s'il n'y a pas d'image à montrer (G-code sans
    /// vignette, clé prise par l'impression) : la case doit montrer ce qu'elle montre sans fichier
    bool load_step();
    /// PAGES-13 : la clé est à l'impression, la lecture attend qu'elle se libère (la case vide en attendant)
    bool waiting_usb() const { return usb_busy; }

protected:
    void unconditionalDraw() override;
    bool ready() override; ///< l'image est gardée : elle couvre la case d'une passe, sans lire la clé

private:
    bool usb_busy = false;
    bool drawn = false; ///< l'image est à l'écran, ou il n'y a rien à peindre
    bool loading = false; ///< vignette en cours de lecture sur la clé
    bool missing = false; ///< pas d'image pour ce fichier : la page montre la case vide
    std::optional<ScaledQoiReader> scaler; ///< dans l'écran plutôt que sur la pile de l'interface (6 Ko)
};

class ScreenHome final : public ui::PageScreen {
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
    void update_facts(); ///< durée et poids du dernier fichier
    void show_usb();
    void update_print(); ///< « Imprimer », « Parcourir » ou « Voir » : actif ou non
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
    HomeThumb thumb;
    TabBar tabs;

    std::array<Slot, VirtualToolIndex::count> slots {}; ///< ce que montrent les bobines
    Temps shown_temps;
    bool usb_inserted;
    bool event_in_progress = false;
    uint32_t facts_ms = 0; ///< dernière recherche de la durée et du poids
    MediaState_t media_event = MediaState_t::unknown;
    static bool usb_was_already_inserted; ///< une clé a déjà été vue depuis le démarrage
    static bool need_check_wifi_credentials;
    // La clé à sa dernière lecture : le dossier n'est relu que s'ils changent
    static uint16_t scanned_mount;
    static uint32_t scanned_changes;

#if HAS_NFC()
    std::optional<nfc::SharedEnabler> nfc_enable { std::in_place };
#endif
};

} // namespace od3d
