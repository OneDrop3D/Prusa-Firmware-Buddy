/// @file
/// OneDrop3D (F1, interface G) : éléments de menu à nous placés dans des menus de Prusa (en-tête léger, sans écran).
#pragma once

#include <array>
#include <i_window_menu_item.hpp>
#include <gui/menu_item/menu_item_select_menu.hpp>
#include <WindowMenuSwitch.hpp>

namespace od3d {

/// Une ligne de menu qui ouvre un écran (sa flèche : expands) ou agit : son texte traduit ici, pas dans chaque constructeur
class MenuLink : public IWindowMenuItem {
protected:
    MenuLink(const char *msgid, const img::Resource *icon, expands_t expands = expands_t::yes);
};

/// Contrôle › « Axes du MMU » : ouvre les moteurs du MMU (sélecteur, galet, poulie)
class MI_MMU_AXES final : public MenuLink {
public:
    MI_MMU_AXES();
    void click(IWindowMenu &) override;
};

/// Réglages › Système › « Mise à jour » (19/12) : ouvre la page des mises à jour automatiques (screen_update_od3d.cpp)
class MI_UPDATE final : public IWindowMenuItem {
public:
    MI_UPDATE();
    void click(IWindowMenu &) override;

private:
    std::array<char, 64> text {};
};

/// Réglages › Lumières › « Animations de la barre » (17/12) : la barre LED aux couleurs du filament, ou comme Prusa
class MI_LED_BAR final : public MenuItemSwitch {
public:
    MI_LED_BAR();

protected:
    bool on_item_selected(const OnItemSelectedArgs &args) override;
};

/// Contrôle › « Musique des moteurs » (F18) : ouvre l'écran de la musique des moteurs
class MI_MOTOR_MUSIC final : public MenuLink {
public:
    MI_MOTOR_MUSIC();
    void click(IWindowMenu &) override;
};

/// Réglages › Fonctions OneDrop3D › « Vitesses critiques » (F22) : ouvre la carte des vitesses critiques
class MI_SPEED_MAP final : public MenuLink {
public:
    MI_SPEED_MAP();
    void click(IWindowMenu &) override;
};

/// Paramètres › « Vitesse » (retour du 26/11) : les modes de vitesse et le réglage à la main (screen_printing_od3d.cpp)
class MI_SPEED_MODES final : public MenuLink {
public:
    MI_SPEED_MODES();
    void click(IWindowMenu &) override;
};

/// Paramètres › « Bobines » (17/12) : la couleur que le fichier demande et la bobine de chaque outil ; la bobine se change
/// jusqu'à son chargement (ScreenSpoolMap, screen_mmu_od3d.cpp). Cachée sans MMU et pour un fichier stylo
class MI_SPOOL_REMAP final : public MenuLink {
public:
    MI_SPOOL_REMAP();
    void click(IWindowMenu &) override;
};

/// Paramètres › « Températures des bobines » (19/12) : impression et ramming de chaque bobine du fichier, gardés jusqu'à la
/// fin (hand_temps_od3d.hpp, screen_mmu_od3d.cpp). Cachée sans MMU et pour un fichier d'une seule bobine
class MI_SPOOL_TEMPERATURES final : public MenuLink {
public:
    MI_SPOOL_TEMPERATURES();
    void click(IWindowMenu &) override;
};

/// Réglages › Fonctions OneDrop3D › « Amortissement des axes » (F33) : ζ et Q de X et Y, à appliquer à l'input shaper
class MI_DAMPING final : public MenuLink {
public:
    MI_DAMPING();
    void click(IWindowMenu &) override;
};

/// Réglages › Fonctions OneDrop3D › « Réponse du ventilateur » (N3) : temps de montée du ventilateur pièce mesuré
/// (M2001), qui règle la ventilation anticipée (F26)
class MI_FAN_RESPONSE final : public MenuLink {
public:
    MI_FAN_RESPONSE();
    void click(IWindowMenu &) override;
};

/// Réglages › Fonctions OneDrop3D › Température de la buse › « Mesurer la dilatation » (M2003) : ouvre son écran
class MI_NOZZLE_EXPANSION final : public MenuLink {
public:
    MI_NOZZLE_EXPANSION();
    void click(IWindowMenu &) override;
};

/// Réglages › Fonctions OneDrop3D › « Accélération du filament » (M2000) : l'écran de l'emplacement chargé
class MI_E_JUMP final : public MenuLink {
public:
    MI_E_JUMP();
    void click(IWindowMenu &) override;
};

/// Réglages › Réseau (bloc, 08/12) : association de PrintForge, un code à 6 chiffres valable tant que le message est
/// ouvert (5 minutes au plus) ; défini dans screen_menu_od3d.cpp
class MI_PAIR_PRINTFORGE final : public MenuLink {
public:
    MI_PAIR_PRINTFORGE();
    void click(IWindowMenu &) override;
};

/// Réglages › Système › « Diagnostic » : outils de développement et de support de Prusa, sortis des autres menus
class MI_DIAGNOSTICS final : public MenuLink {
public:
    MI_DIAGNOSTICS();
    void click(IWindowMenu &) override;
};

/// Le nom du thème en place, traduit
string_view_utf8 theme_name();

/// Réglages › Interface › « Thème » (demandes du 08/12) : ouvre le choix du thème par catégories (screen_themes_od3d.hpp)
class MI_THEME final : public MenuLink {
public:
    MI_THEME();

protected:
    void click(IWindowMenu &menu) override;

private:
    std::array<char, 48> label;
};

} // namespace od3d
