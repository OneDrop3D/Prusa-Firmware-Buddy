/// @file
/// OneDrop3D : choix du thème (Réglages › Interface › Thème, demandes du 08/12). D'abord les catégories en tuiles (taille
/// et style de la tuile « Fichiers » de l'accueil), puis les thèmes de la catégorie, en tuiles avec un aperçu de leur
/// illustration. Molette, toucher, retour et glissement comme sur nos autres écrans. Règles : doc/od3d/DESIGN.md.
#pragma once

#include "theme_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>

namespace od3d {

/// Enregistre et met en place le thème, puis reconstruit l'écran ouvert à sa place (pile inchangée) : seul chemin pour
/// changer de thème
void apply_theme(theme::Id id);

/// Tuile d'une catégorie : icône, nom, et le thème actuel s'il en fait partie (sinon le nombre de thèmes)
class ThemeCategoryTile : public Card {
public:
    ThemeCategoryTile(window_t *parent, Rect16 body, theme::Category category);

protected:
    void draw_content(Rect16 body) override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    theme::Category category;
};

/// Tuile d'un thème : aperçu de son illustration (ou de ses couleurs), nom ; contour de l'accent pour le thème actuel
class ThemeTile : public Card {
public:
    ThemeTile(window_t *parent, Rect16 body, theme::Id id);

protected:
    void draw_content(Rect16 body) override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    theme::Id id;
};

class ScreenThemeCategories : public Screen {
public:
    ScreenThemeCategories();

private:
    Header header;
    std::array<ThemeCategoryTile, size_t(theme::Category::count)> tiles;
    TabBar tabs;

    template <size_t... I>
    ScreenThemeCategories(std::index_sequence<I...>);
};

/// Les thèmes de la catégorie choisie (la dernière tuile de catégorie touchée)
class ScreenThemeList : public Screen {
public:
    ScreenThemeList();

private:
    static constexpr size_t max_tiles = 12; ///< 4 rangées de 3 : la plus grande catégorie (écuries)
    Header header;
    std::array<ThemeTile, max_tiles> tiles;
    TabBar tabs;

    template <size_t... I>
    ScreenThemeList(std::index_sequence<I...>);
};

} // namespace od3d
