/// @file
/// OneDrop3D (F38) : Réglages › Fonctions OneDrop3D › « Sécurité collision » (feature/od3d/collision_od3d.hpp).
/// Interrupteur (coupé par défaut), sensibilité (faible / normale / élevée), action (mettre en pause / prévenir
/// seulement), dernier choc relevé et essai à la buse froide. Menu de Prusa dessiné en style G (menu_od3d) : doigt et
/// molette ; aucun windowEvent redéfini. L'essai a son écran (ScreenCollisionTest), où la pastille ramène.
#pragma once

#include "menu_items_od3d.hpp"
#include "accelerometer_guide_od3d.hpp"
#include "atelier_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <basic_screen_menu.hpp>
#include <WindowItemFormatableLabel.hpp>
#include <WindowMenuItems.hpp>
#include <WindowMenuSwitch.hpp>

namespace od3d {

/// Fonctions OneDrop3D › « Sécurité collision »
class MI_COLLISION final : public MenuLink {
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
    void Loop() override;
};

/// Pic de la dernière impulsion relevée [g], mis à jour en direct (réglage des seuils, essai)
class MI_COLLISION_LAST final : public MenuItemAutoUpdatingLabel<int> {
public:
    MI_COLLISION_LAST();
};

/// Essai à la buse froide : 60 s armé hors impression, sur son écran
class MI_COLLISION_TEST final : public MenuLink {
public:
    MI_COLLISION_TEST();
    void click(IWindowMenu &) override;
};

class ScreenCollision final : public BasicScreenMenu<MI_COLLISION_ENABLE, MI_COLLISION_SENSITIVITY, MI_COLLISION_ACTION, MI_COLLISION_LAST, MI_COLLISION_TEST> {
public:
    ScreenCollision();
};

/// Essai de la sécurité collision (retour du 08/12, T95) : sur un seul écran, la consigne, la force lue en direct, les
/// chocs comptés (1/3…), le temps restant, puis un bilan net. Ouvert par « Essai, buse froide » ; la pastille de
/// l'en-tête y ramène pendant l'essai (elle menait aux réglages). Dessiné en page (T107 : draw_hit) ; « Réessayer » en
/// bas à gauche, inactif pendant l'essai (rien ne l'arrête), et pris par la molette à la fin.
class ScreenCollisionTest final : public ui::PageScreen {
public:
    ScreenCollisionTest();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void update();

    StringViewUtf8Parameters<4> info_params;
    Header header;
    HitModel model {};
    ui::Zone again;
    TabBar tabs;
    std::array<char, 176> info_text {};
    std::array<char, 16> force_text {}, hits_text {}, time_text {}, threshold_text {}; ///< textes à l'écran
    std::array<char, 128> message_text {};
    uint32_t force_ms = 0; ///< dernière lecture de la force
    uint32_t shown_key = 0xffffffff; ///< le bilan affiché (verdict et ses nombres)
};

/// Lance l'essai (refusé pendant une impression ou buse chaude, avec un message) ; vrai s'il part
bool start_collision_test();

} // namespace od3d
