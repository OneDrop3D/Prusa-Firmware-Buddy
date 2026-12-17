/// @file
/// OneDrop3D (F1, interface G ; T105 : en page, l'image du modèle, le bandeau d'état) : écran « Impression »
/// (SPEC_G.md §3.12). DialogHandler l'ouvre à la place de
/// screen_printing_data_t (FSM Printing) ; il en reprend la logique : états de l'impression, pause, reprise, saut,
/// arrêt avec la confirmation de Prusa, fin (réimprimer, accueil), « Set Ready » de Connect, messages d'état,
/// compteur. Les erreurs, la reprise après coupure et les collisions restent les écrans et dialogues de Prusa.
#pragma once

#include "page_printing_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "thumbnail_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <optional>

namespace od3d {

/// Une impression est ouverte, de son départ jusqu'à « Accueil » après la fin (FSM Printing)
bool print_active();

/// L'impression est terminée ou arrêtée : son écran de fin ne vit que tant qu'il est sur la pile (DialogHandler)
bool print_ended();

/// Onglet Imprimer : l'écran Impression pendant une impression, sinon les fichiers, aussi après la fin (la pile redevient
/// [accueil, écran])
void open_print_tab();

class ScreenPrinting;

/// Aperçu de l'impression : vignette grisée au-dessus de la hauteur imprimée, trait orange à la limite (un fichier stylo :
/// le dessin entier, sans gris ni trait). L'image (156 × 86)
/// est lue sur la clé une fois, au tout début (0 %, pendant la chauffe), écrite en flash externe par la tâche de fond,
/// puis relue de là à chaque dessin : rien en RAM, plus aucune lecture de la clé ensuite (T114). Sinon l'icône reste.
/// Fenêtre directe de la page (T105). Gardée en flash externe, elle est prête : le flux saute le puits et elle s'y peint à
/// son tour (case, image, trait), sans puits vide ni icône avant elle ; sinon peinte après le flux, sur le puits.
class PrintThumb : public ui::Direct {
public:
    PrintThumb(ScreenPrinting &screen, Rect16 rect);
    ~PrintThumb();

    /// pen : fichier stylo, le dessin entier, sans gris ni trait (un tracé n'avance pas de bas en haut)
    void set_progress(uint8_t percent, bool pen);

    /// LOOP : la lecture unique du début, par bandes
    void load_step();

    /// L'image est à l'écran (sinon l'icône)
    bool has_image() const;

    /// La lecture unique du début est en cours, ou encore possible (au LOOP qui suit le premier dessin)
    bool reading() const;

protected:
    void unconditionalDraw() override;
    bool ready() override; ///< l'image est gardée : case, image et trait couvrent le puits d'une passe

private:
    bool can_start() const; ///< la lecture du début peut commencer (sauf le premier dessin, attendu par load_step)

    ScreenPrinting &screen;
    uint16_t grey_rows;
    uint16_t drawn_rows; ///< lignes grises à l'écran ; no_image : la case et son icône
    bool whole = false; ///< fichier stylo : jamais de gris (grey_rows suit tout de même l'avancement, pour can_start)
    bool loading = false;
    bool tried = false; ///< une lecture au plus par ouverture de l'écran
    uint32_t store_wait_ms = 0; ///< lecture finie, image donnée à la tâche de fond : dessinée quand elle est écrite ; 0 sans
};

/// L'écran Impression (T105) : la page de page_printing_od3d.hpp, une cible par élément actif, l'image du modèle en
/// fenêtre directe. Le bandeau d'état y a sa place fixe ; l'en-tête garde alors son titre et ses températures.
class ScreenPrinting final : public ui::PageScreen {
public:
    ScreenPrinting();

    std::optional<ScaledQoiReader> scaler; ///< dans l'écran plutôt que sur la pile de l'interface (6 Ko)

    /// Fichier stylo : le guide (stylo_gui::step) s'ouvre après la lecture de la vignette du début, sinon il la couperait
    bool thumb_reading() const { return thumb.reading(); }

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    /// États de screen_printing_data_t (printing_state_t)
    enum class PrintState : uint8_t {
        initial,
        printing,
        skippable,
        pausing,
        paused,
        resuming,
        aborting,
        reheating,
        stopped,
        printed,
    };

    void update();
    void update_state();
    void update_pen(); ///< fichier stylo (T129) : pastille, « Stylo 1 sur 2 : Noir », appui (stylo_gui::printing)
    void update_buttons();
    void update_info();
    void update_status(bool force); ///< force : relire op_status même sans changement
    void reprint();
    void on_speed();
    void on_live_z();
    void on_tune();
    void on_pause();
    void on_sleep();
    void on_stop();

    Header header;
    PrintingModel model;
    ui::WideZone band; ///< UI-09 : touchés sur 44 px de haut (status_touch)
    ui::WideZone cancel;
    ui::Zone buttons[PrintingModel::tags - PrintingModel::tag_speed]; ///< les blocs, dans l'ordre de la grille
    PrintThumb thumb; ///< après le flux : par-dessus le puits
    TabBar tabs;

    std::array<char, 48> info {}; ///< le bandeau au repos : étape du PA, message de Prusa, prochain changement, fichier
    uint8_t info_serial = 0; ///< change avec info (le bandeau le montre par son adresse, UI-03)
    uint32_t spin_ms = 0;
    uint8_t status_serial = 0;
    PrintState state = PrintState::initial;
    bool stop_pressed = false;
    bool pen_less = false, pen_more = false; ///< fichier stylo : « Appui − », « Appui + » permis (hors pause)
    bool waiting_for_abort = false; ///< arrêt demandé pendant le palpage (G29) : renvoyé quand il se termine
};

} // namespace od3d
