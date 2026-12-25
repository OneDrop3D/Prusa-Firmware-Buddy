/// @file
/// OneDrop3D : écran « Assistant de calibration » (demande du 22/11), ouvert depuis Réglages › Fonctions OneDrop3D, et
/// une seule fois au démarrage d'un firmware aux calibrations nouvelles ou changées (calibration_prompt_at_boot()).
/// Un seul écran dont le contenu suit les étapes :
/// proposition (calibrations à faire, durée) → « Avez-vous un accéléromètre ? » → buse sous 40 °C (température en
/// direct, ventilateur) → « Fixez l'accéléromètre » (vérifié ; une pose mauvaise y revient, avec sa raison) → tests à
/// l'accéléromètre en série → « Retirez l'accéléromètre » → « Plateau vide et propre ? » → MPC et mesures par bobine en
/// série → bilan (toucher un échec le refait, les autres résultats restent). Les séries tournent dans Marlin (M1989,
/// calib_assistant_od3d.hpp) : l'écran peut être quitté, la pastille de l'en-tête les montre et y ramène. L'état de
/// l'assistant survit à l'écran.
#pragma once

#include "atelier_od3d.hpp"
#include "page_calibrations_od3d.hpp"
#include "page_screen_od3d.hpp"

#include <array>
#include <optional>
#include <utility>
#include <feature/od3d/calib_registry_od3d.hpp>
#include <WindowMenuItems.hpp>
#include <i_window_menu_item.hpp>
#include <option/has_input_shaper_calibration.h>
#include <option/has_manual_belt_tuning.h>
#include <string_view_utf8.hpp>
#include <WindowMenuSwitch.hpp>

namespace od3d {

#if HAS_MANUAL_BELT_TUNING() && HAS_INPUT_SHAPER_CALIBRATION()
/// Au démarrage (guimain) : vrai si l'écran doit s'ouvrir, une seule fois par calib_registry::signature() — imprimante
/// neuve ou premier démarrage d'un firmware dont une calibration est nouvelle ou a changé de version, et quelque chose
/// à faire ; empilé avant les écrans de première mise en route de Prusa (ses tests d'abord sur une imprimante neuve)
bool calibration_prompt_at_boot();

/// L'assistant attend l'utilisateur ou fait une série (pas la proposition ni le bilan) : la pastille le montre
bool calibration_assistant_active();

/// Nom court de ce que fait l'assistant (test en cours, sinon « Calibration »), pour la pastille
string_view_utf8 calibration_assistant_name();

/// Une série de l'assistant tourne : les assistants de Prusa qu'elle lance (input shaper, phase stepping, sans question)
/// ne prennent pas l'écran (DialogHandler) ; l'écran de l'assistant et la pastille les montrent
bool calibration_series_running();

/// À chaque tour de nos écrans : si l'utilisateur suit la série (l'assistant, ou l'écran de l'étape d'avant, est à
/// l'écran), l'écran de la mesure qui commence s'ouvre (courbes en direct) ; retour à l'assistant pour les étapes sans
/// écran à nous et à la fin de la série. Série « Chauffe » finie pendant qu'on est ailleurs : l'assistant passe au bilan
void calibration_follow();

/// Avant d'arrêter une mesure depuis son écran : vrai hors série (l'écran l'arrête). Pendant une série, demande
/// confirmation, puis l'assistant passe l'étape lui-même si elle n'a pas changé (CALIB-4) : faux, l'écran n'arrête rien
bool confirm_stop_measure();

/// Pendant que les courbes de l'input shaper sont à l'écran, `update()` de l'assistant ne tourne pas : le « Abandonner » de
/// l'assistant de Prusa, demandé par « Annuler », s'y poursuit d'ici, à chaque tour (CAL-10)
void keep_wizard_aborted();
#else
// Pas d'assistant : les écrans de mesure à l'accéléromètre s'arrêtent sans question
inline bool calibration_prompt_at_boot() { return false; }
inline bool calibration_assistant_active() { return false; }
inline string_view_utf8 calibration_assistant_name() { return string_view_utf8::MakeNULLSTR(); }
inline bool calibration_series_running() { return false; }
inline void calibration_follow() {}
inline bool confirm_stop_measure() { return true; }
inline void keep_wizard_aborted() {}
#endif

/// L'assistant (T107 : page draw_assistant). Une tuile par test du registre : son nom en clair, dessous le terme de Prusa ou où
/// il en est, à droite le repère de son état (coche, anneau, disque, tiret, erreur ; chevron : à la main, ouvre son écran ;
/// éteinte : sans objet) ; ses chiffres s'ouvrent au toucher dans le bilan
class ScreenCalibAssistant final : public ui::PageScreen {
public:
    ScreenCalibAssistant();
    ~ScreenCalibAssistant();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    ScreenCalibAssistant(std::index_sequence<I...>);

    void update(); ///< passe d'une étape à l'autre, puis redessine ce qui a changé
    void show(); ///< texte, tuiles et boutons de l'étape
    void turn_page(int by); ///< les tests suivants ou précédents
    void clicked(uint8_t tag);

    // Ordre de construction = ordre de la molette
    Header header;
    AssistantModel model;
    ui::Zone tiles[AssistantModel::cells];
    ui::Zone button_a;
    ui::Zone button_b;
    ui::Zone button_c;
    ui::Zone turn; ///< « 1/3 »
    TabBar tabs;

    static constexpr size_t running_size = 32; ///< la fin d'info_text pendant la série : « En cours · 54 % »
    std::array<char, 240> info_text {}; ///< les lignes au-dessus des tuiles, ou la consigne (son titre, puis le reste)
    StringViewUtf8Parameters<64> info_params; ///< les textes mis en forme, copiés dans info_text
    uint32_t shown_key = 0xffffffff; ///< ce qui est affiché (étape, températures, avancement) : redessiné s'il change
    uint8_t buttons_stage = 0xff; ///< étape dont les boutons portent les libellés
    uint8_t focus_stage = 0xff; ///< étape dont le focus a été posé
    bool motors_held = false; ///< od3d::sleep::hold_motors : de la buse qui refroidit à la fin des tests à l'accéléromètre
    size_t tests_shown = size_t(-1); ///< tests montrés, toutes pages : calibration rapide, les essentiels seulement (premier show() : à poser)
    uint8_t shown_page = 0xff;
    uint16_t followed = 0xffff; ///< étape de la série dont la page a été montrée
    uint32_t busy_ms; ///< dernier tour où l'imprimante travaillait, ou n'attendait pas la buse froide (Stage::cooling)
};

/// Ouvre l'assistant (proposition) : quick, la « Calibration rapide » (essentielles, à la suite) ; sinon toutes les
/// calibrations, par série. only : ce test seul, refait en entier (ligne d'une calibration du menu). Une session en
/// cours, ou un bilan pas encore vu, est seulement montré
void open_calibration_assistant(bool quick, uint32_t only = 0);

/// Calibrage de l'imprimante › « Calibration rapide » : les essentielles à la suite, durée totale annoncée
class MI_CALIB_ASSISTANT final : public IWindowMenuItem {
public:
    MI_CALIB_ASSISTANT();
    void click(IWindowMenu &) override;

private:
    StringViewUtf8Parameters<8> label_params;
};

/// Calibrage de l'imprimante › une calibration essentielle (ou, dans les avancées, le PA par bobine) :
/// son nom simple et sa durée, son état à droite (fait le jj/mm, à faire, échec ; par bobine : combien restent) ; le
/// toucher la refait seule (tube PTFE : son écran, ScreenPtfe). Cachée si sans objet ici.
/// Valeur sur 14 caractères (pas les 22 de WI_LAMBDA_LABEL_t) : le nom garde sa place
class MI_CALIB_TEST : public IWindowMenuItem {
public:
    explicit MI_CALIB_TEST(calib_registry::Test test);
    void click(IWindowMenu &) override;

protected:
    void printExtension(Rect16 extension_rect, Color color_text, Color color_back, ropfn raster_op) const override;

private:
    calib_registry::Test test;
    StringViewUtf8Parameters<8> label_params;
};

template <calib_registry::Test test_>
class MI_CALIB_TEST_N final : public MI_CALIB_TEST {
public:
    MI_CALIB_TEST_N()
        : MI_CALIB_TEST(test_) {}
};

/// Calibrations avancées › « Toutes les calibrations » : l'assistant avec tous les tests, par série
class MI_CALIB_ALL final : public IWindowMenuItem {
public:
    MI_CALIB_ALL();
    void click(IWindowMenu &) override;
};

/// Réglages › Fonctions OneDrop3D › « Accéléromètre disponible » : interrupteur (jamais répondu : Non, l'assistant demande)
class MI_ACCELEROMETER final : public WI_ICON_SWITCH_OFF_ON_t {
public:
    MI_ACCELEROMETER();

protected:
    void OnChange(size_t old_index) override;
};

} // namespace od3d
