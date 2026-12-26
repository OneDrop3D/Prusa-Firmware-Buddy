/// @file
/// OneDrop3D : choix du thème (Réglages › Écran › Thème, demandes du 08/12 ; en page depuis T109). D'abord les catégories
/// en tuiles : les nôtres, puis celles des thèmes personnels (doc/od3d/THEME_PERSO.md, « Mes thèmes » pour ceux sans
/// catégorie), puis « Importer depuis la clé » et « LED du thème ». Puis les thèmes de la catégorie, en tuiles qui
/// remplissent la page (leur grille dépend de leur nombre : page_themes_od3d.hpp), avec la vignette de leur scène et un
/// trait de leur accent ; le thème actuel a l'aspect « sélectionné » (contour de l'accent) et une coche sur sa vignette.
/// Toucher un thème personnel déjà en place propose de le supprimer. Molette, toucher, retour et glissement comme sur nos
/// autres écrans. Règles : doc/od3d/DESIGN.md § 5.
///
/// Chaque écran dessine par sa page (ui::PageScreen) : une cible (ui::Zone) par tuile ; la vignette est une fenêtre
/// directe (ThemeThumb) posée sur sa case d'aperçu, lue d'un bloc dans la flash externe le temps de son dessin. En source
/// du Canvas, une rangée de 3 vignettes (11 à 20 Ko chacune) devrait tenir au tas en même temps.
#pragma once

#include "page_screen_od3d.hpp"
#include "page_themes_od3d.hpp"
#include "theme_od3d.hpp"
#include "theme_perso_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <utility>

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
    std::array<char, 13> text {}; ///< file : nom court (8.3) du fichier sur la clé ; catégorie : « 7 thèmes »
    Color accent {}, surface {}, screen {}; ///< aperçu sans vignette, trait de l'accent
    uint32_t tile_at = 0, tile_size = 0; ///< vignette dans le fichier de l'emplacement
    theme_perso::Error error = theme_perso::Error::ok; ///< file : refusé à la lecture de son en-tête
};

/// Les tuiles d'une page du choix, calculées à la construction de l'écran (gardées par lui : noms, clics)
struct ThemeTilePlan {
    std::array<ThemeTileInfo, ThemesModel::max_tiles> tiles;
    size_t n = 0;
};

/// Vignette d'une tuile, posée sur sa case d'aperçu (fenêtre directe) : la scène du thème (tiles.art, ou la vignette du
/// fichier d'un thème personnel) réduite pour couvrir la case, ou ses couleurs sans vignette ; la coche du thème en place
/// par-dessus (checks). Elle couvre toujours toute sa case : le flux de la page saute sa place
class ThemeThumb final : public ui::Direct {
public:
    ThemeThumb(ui::PageScreen *screen, Rect16 rect, const ThemeTileInfo &info, bool checks, const ui::Zone &zone);

protected:
    void unconditionalDraw() override;
    bool ready() override { return true; }

private:
    const ThemeTileInfo &info;
    bool checks;
    const ui::Zone &zone; ///< la cible de sa tuile : ses coins arrondis prennent la couleur de la tuile, ciblée ou non
};

class ScreenThemeCategories final : public ui::PageScreen {
public:
    ScreenThemeCategories();
    static constexpr size_t max_tiles = ThemesModel::max_tiles; ///< les nôtres, 5 catégories personnelles, importer, LED

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override; ///< un clic ; un thème reçu par le réseau

private:
    template <size_t... I>
    explicit ScreenThemeCategories(std::index_sequence<I...>);

    uint32_t changes;
    ThemeTilePlan plan;
    ThemesModel model;
    Header header;
    ui::Zone zones[max_tiles];
    ThemeThumb thumbs[max_tiles];
    TabBar tabs;
};

/// Les thèmes de la catégorie choisie (la dernière tuile de catégorie touchée), ou les fichiers de la clé à importer
class ScreenThemeList final : public ui::PageScreen {
public:
    ScreenThemeList();
    static constexpr size_t max_tiles = ThemesModel::max_tiles; ///< 4 rangées de 3 : la plus grande catégorie (écuries)

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override; ///< un clic ; un thème reçu par le réseau

private:
    template <size_t... I>
    explicit ScreenThemeList(std::index_sequence<I...>);

    uint32_t changes;
    ThemeTilePlan plan;
    ThemesModel model;
    Header header;
    ui::Zone zones[max_tiles];
    ThemeThumb thumbs[max_tiles];
    TabBar tabs;
};

} // namespace od3d
