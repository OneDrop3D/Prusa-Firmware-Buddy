/// @file
/// OneDrop3D : choix du thème (Réglages › Écran › Thème, demandes du 08/12). D'abord les catégories en tuiles sur 2
/// colonnes, puis les thèmes de la catégorie, en tuiles qui remplissent la page (leur grille dépend de leur nombre), avec
/// la vignette de leur scène (tiles.art, un seul fichier) et un trait de leur accent ; le thème actuel a un contour et une
/// coche de l'accent. Molette, toucher, retour et glissement comme sur nos autres écrans. Règles : doc/od3d/DESIGN.md.
#pragma once

#include "theme_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>

namespace od3d {

/// Enregistre et met en place le thème, puis reconstruit l'écran ouvert à sa place (pile inchangée) : seul chemin pour
/// changer de thème
void apply_theme(theme::Id id);

/// Tuile d'une catégorie : vignette du thème actuel s'il en fait partie (sinon du premier), icône, nom, et le thème actuel
/// (sinon le nombre de thèmes)
class ThemeCategoryTile : public Card {
public:
    ThemeCategoryTile(window_t *parent, Rect16 body, theme::Category category);

protected:
    void draw_content(Rect16 body) override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    theme::Category category;
};

/// Tuile d'un thème : vignette de sa scène (ou ses couleurs), trait de son accent, nom ; contour de l'accent pour le thème
/// actuel
class ThemeTile : public Card {
public:
    ThemeTile(window_t *parent, Rect16 body, theme::Id id);

protected:
    void draw_content(Rect16 body) override;
    void unconditionalDraw() override; ///< le thème actuel : contour de l'accent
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
