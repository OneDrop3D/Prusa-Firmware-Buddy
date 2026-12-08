/// @file
/// OneDrop3D (F38) : Réglages › Fonctions OneDrop3D › « Sécurité collision » (feature/od3d/collision_od3d.hpp).
/// Interrupteur (coupé par défaut), sensibilité (faible / normale / élevée), action (mettre en pause / prévenir
/// seulement), dernier choc relevé et essai à la buse froide. Menu de Prusa dessiné en style G (menu_od3d) : doigt et
/// molette ; aucun windowEvent redéfini. L'essai a son écran (ScreenCollisionTest), où la pastille ramène.
#pragma once

#include "atelier_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <basic_screen_menu.hpp>
#include <WindowItemFormatableLabel.hpp>
#include <WindowMenuItems.hpp>
#include <WindowMenuSwitch.hpp>

namespace od3d {

/// Fonctions OneDrop3D › « Sécurité collision »
class MI_COLLISION final : public IWindowMenuItem {
public:
    MI_COLLISION();
    void click(IWindowMenu &) override;
};

class MI_COLLISION_ENABLE final : public WI_ICON_SWITCH_OFF_ON_t {
public:
    MI_COLLISION_ENABLE();
    void OnChange(size_t) override;
};

class MI_COLLISION_SENSITIVITY final : public MenuItemSwitch {
public:
    MI_COLLISION_SENSITIVITY();

protected:
    bool on_item_selected(const OnItemSelectedArgs &args) override;
};

class MI_COLLISION_ACTION final : public MenuItemSwitch {
public:
    MI_COLLISION_ACTION();

protected:
    bool on_item_selected(const OnItemSelectedArgs &args) override;
};

/// Pic de la dernière impulsion relevée [g], mis à jour en direct (réglage des seuils, essai)
class MI_COLLISION_LAST final : public MenuItemAutoUpdatingLabel<int> {
public:
    MI_COLLISION_LAST();
};

/// Essai à la buse froide : 60 s armé hors impression, sur son écran
class MI_COLLISION_TEST final : public IWindowMenuItem {
public:
    MI_COLLISION_TEST();
    void click(IWindowMenu &) override;
};

class ScreenCollision final : public BasicScreenMenu<MI_COLLISION_ENABLE, MI_COLLISION_SENSITIVITY, MI_COLLISION_ACTION, MI_COLLISION_LAST, MI_COLLISION_TEST> {
public:
    ScreenCollision();
};

/// Carte des valeurs de l'essai : son fond, les titres des trois colonnes et le seuil (les valeurs sont ses voisines)
class HitTestCard final : public window_t {
public:
    HitTestCard(window_t *parent, Rect16 rect);

protected:
    void unconditionalDraw() override;
};

/// Essai de la sécurité collision (retour du 08/12, T95) : sur un seul écran, la consigne, la force lue en direct, les
/// chocs comptés (1/3…), le temps restant, puis un bilan net. Ouvert par « Essai, buse froide » ; la pastille de
/// l'en-tête y ramène pendant l'essai (elle menait aux réglages).
class ScreenCollisionTest final : public Screen {
public:
    ScreenCollisionTest();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void update();

    StringViewUtf8Parameters<4> info_params; ///< avant info, qui garde le texte formaté dedans
    Header header;
    window_text_t info;
    HitTestCard card;
    window_text_t force;
    window_text_t hits;
    window_text_t time;
    window_text_t message;
    Button again;
    TabBar tabs;
    std::array<char, 16> force_text {}, hits_text {}, time_text {}; ///< textes à l'écran
    std::array<char, 128> message_text {};
    uint32_t force_ms = 0; ///< dernière lecture de la force
    int8_t shown_tone = -1; ///< couleur du bilan posée
};

/// Lance l'essai (refusé pendant une impression ou buse chaude, avec un message) ; vrai s'il part
bool start_collision_test();

} // namespace od3d
