/// @file
/// OneDrop3D : choix du thème (Réglages › Écran › Thème, demandes du 08/12). D'abord les catégories en tuiles : les
/// nôtres, puis celles des thèmes personnels (doc/od3d/THEME_PERSO.md, « Mes thèmes » pour ceux sans catégorie), puis
/// « Importer depuis la clé » et « LED du thème ». Puis les thèmes de la catégorie, en tuiles qui remplissent la page
/// (leur grille dépend de leur nombre), avec la vignette de leur scène et un trait de leur accent ; le thème actuel a un
/// contour et une coche de l'accent. Toucher un thème personnel déjà en place propose de le supprimer. Molette, toucher,
/// retour et glissement comme sur nos autres écrans. Règles : doc/od3d/DESIGN.md.
#pragma once

#include "theme_od3d.hpp"
#include "theme_perso_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>

namespace od3d {

/// Enregistre et met en place le thème, puis reconstruit l'écran ouvert à sa place (pile inchangée) : seul chemin pour
/// changer de thème
void apply_theme(theme::Id id);

/// Comme apply_theme, pour le thème personnel de l'emplacement slot ; false s'il est absent ou abîmé (rien ne change)
bool apply_perso_theme(uint8_t slot);

/// Démarrage (guimain.cpp) : le thème enregistré, personnel compris (absent ou abîmé : Classique), sons et LED compris ;
/// ne reconstruit aucun écran
void apply_stored_theme();

/// Boucle de nos écrans (Screen) : un thème rangé ou retiré par le réseau remet en place le thème actif s'il a changé
/// (Classique s'il a été retiré)
void follow_theme_changes();

/// Ce qu'une tuile du choix montre
struct ThemeTileInfo {
    enum class Kind : uint8_t { builtin, perso, import, leds, file };
    Kind kind = Kind::builtin;
    theme::Category category = theme::Category::classic; ///< builtin (catégorie et tuile de catégorie)
    theme::Id id = theme::Id::classic; ///< builtin (tuile de thème)
    uint8_t slot = 0; ///< perso : emplacement (tuile de thème) ou thème montré (tuile de catégorie)
    uint8_t count = 0; ///< tuile de catégorie : nombre de thèmes
    bool current = false; ///< contient le thème en place, ou l'est
    std::array<char, theme_perso::name_size> name {}; ///< nom du thème ou de la catégorie
    std::array<char, 13> file {}; ///< file : nom court (8.3) du fichier sur la clé
    Color accent, surface, screen; ///< aperçu sans vignette
    uint32_t tile_at = 0, tile_size = 0; ///< vignette dans le fichier de l'emplacement
    theme_perso::Error error = theme_perso::Error::ok; ///< file : refusé à la lecture de son en-tête
};

/// Les tuiles d'une page du choix, calculées à la construction de l'écran (sur la pile, rien de statique)
struct ThemeTilePlan {
    std::array<ThemeTileInfo, 12> tiles;
    size_t n = 0;
};

class ThemeCategoryTile : public Card {
public:
    ThemeCategoryTile(window_t *parent, Rect16 body, const ThemeTileInfo &info);

protected:
    void draw_content(Rect16 body) override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    ThemeTileInfo info;
};

/// Tuile d'un thème (ou d'un fichier de la clé, à importer) : vignette de sa scène (ou ses couleurs), trait de son
/// accent, nom ; contour de l'accent pour le thème actuel
class ThemeTile : public Card {
public:
    ThemeTile(window_t *parent, Rect16 body, const ThemeTileInfo &info);

protected:
    void draw_content(Rect16 body) override;
    void unconditionalDraw() override; ///< le thème actuel : contour de l'accent
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    ThemeTileInfo info;
};

class ScreenThemeCategories : public Screen {
public:
    ScreenThemeCategories();
    static constexpr size_t max_tiles = 12; ///< les nôtres, 5 catégories personnelles, importer, LED

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override; ///< un thème reçu par le réseau

private:
    uint32_t changes;
    Header header;
    std::array<ThemeCategoryTile, max_tiles> tiles;
    TabBar tabs;

    template <size_t... I>
    ScreenThemeCategories(const ThemeTilePlan &plan, std::index_sequence<I...>);
};

/// Les thèmes de la catégorie choisie (la dernière tuile de catégorie touchée), ou les fichiers de la clé à importer
class ScreenThemeList : public Screen {
public:
    ScreenThemeList();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override; ///< un thème reçu par le réseau

private:
    uint32_t changes;
    static constexpr size_t max_tiles = 12; ///< 4 rangées de 3 : la plus grande catégorie (écuries)
    Header header;
    std::array<ThemeTile, max_tiles> tiles;
    TabBar tabs;

    template <size_t... I>
    ScreenThemeList(const ThemeTilePlan &plan, std::index_sequence<I...>);
};

} // namespace od3d
