/// @file
/// OneDrop3D : banc d'images du moteur par bandes (PLAN_2026-12-10_interface.md §5). Les vraies fonctions de dessin,
/// rendues sur l'hôte dans 3 thèmes (Classique, Légende, Ferrari), en PPM dans le dossier OD3D_BANC_DIR
/// (build/tests/banc-od3d) ; utils/od3d/banc_images.py en fait des PNG et un index.html.
///
/// Chaque image passe les vérifications du plan (§5.2), sans rien demander :
/// 1. un redessin de 20 rectangles tirés au hasard (graine fixe) donne les points du dessin complet ;
/// 2. des bandes de 1, 2 et 6 lignes donnent la même image ;
/// 3. sans place au tas (Frame de taille 0), ou avec un tas court (Frame de 3 Ko, plein avant la fin de la page) : la
///    même image ;
/// 4. (planches) une case ne peint pas hors de son rectangle agrandi de 2 px ;
/// 5. contraste de chaque texte contre la moyenne des points dessous : 4,5:1 (3:1 en gras sur l'accent), listé dans
///    <image>.contrastes.txt ; une page échoue pour un texte actif sous le seuil (une planche le liste seulement) ;
/// 6. coût : points écrits par page et par bande, dans <image>.cout.txt ;
/// 7. textes trop longs (chaque traduction et chaque tampon du modèle allongés à ~150 octets) : les mêmes redessins
///    partiels donnent encore le dessin complet (un composant qui déborde de son rectangle n'y serait pas repeint) ;
/// 8. (pages) changement de page (T135) : l'écran part comme PageScreen::draw_whole_page l'envoie (l'en-tête, la page d'un
///    flux avec les fenêtres directes prêtes dans ses trous, les onglets) ; chaque rectangle envoyé commence sur la ligne
///    du précédent ou plus bas (sur la même ligne : à sa droite), aucun ne repasse sur un autre, ils couvrent l'écran une
///    fois et donnent le dessin complet ;
/// 9. (pages, thème Classique) les marges : aucun texte ni icône contre le bord de sa carte, le texte au milieu de sa
///    hauteur (marges_test.cpp).
///
/// Emploi :
///   banc::Planche p("boutons");                       // une image par fond et par thème, rendue à la fin de la portée
///   p.cell("primary, repos", w, h, [](ui::Canvas &c, Rect16 r) { ui::button(c, r, …); });
///   banc::page("reglages", draw_settings, exemple_reglages()); // une vraie page, avec ses vérifications
#pragma once

#include <gui/od3d/canvas_od3d.hpp>
#include <gui/od3d/theme_od3d.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

namespace banc {

using namespace od3d;

/// Une image de l'écran : 3 octets par point (bleu, vert, rouge), comme les bandes
struct Image {
    int w = style::screen_w;
    int h = style::screen_h;
    std::vector<uint8_t> px = std::vector<uint8_t>(size_t(style::screen_w) * style::screen_h * 3);

    Color at(int x, int y) const;
    bool operator==(const Image &) const = default;
};

/// Les thèmes des images : Classique, Légende et une écurie
inline constexpr std::array themes { theme::Id::classic, theme::Id::legend, theme::Id::ferrari };
const char *theme_name(theme::Id id);
/// Met le thème en place, avec les illustrations générées pour le banc
void use_theme(theme::Id id);

/// Réglages du rendu (vérifications)
struct Options {
    int rows = 0; ///< hauteur des bandes ; 0 : comme le pilote (ili9488_draw_bands)
    bool heap_full = false; ///< Frame sans place au tas
    size_t frame_max = SIZE_MAX; ///< le plus grand bloc que le tas donne au Frame (tas court : il se remplit en cours de page)
};

/// Recompose rect de la page dans image, bande par bande, comme sur l'imprimante (puis theme::release())
void render(Image &image, Rect16 rect, ui::Paint paint, const void *model, Options options = {});

/// Une page entière : son dessin
using Draw = std::function<void(ui::Canvas &)>;

/// Vérification 9 : les marges de la page, mesurées (marges_test.cpp) ; name : <thème>/page-<nom>
void check_margins(const std::string &name, const Draw &draw);

/// Une vraie page, dans les 3 thèmes, avec les vérifications 1, 2, 3, 5, 6, 7, 8 et 9. directs : les rectangles de ses
/// fenêtres directes (vignettes, ui::Direct), des trous du flux à la vérification 8
void page(const char *name, const Draw &draw, const std::vector<Rect16> &directs = {});

template <class Model>
void page(const char *name, void (*draw)(ui::Canvas &, const Model &), const Model &model, const std::vector<Rect16> &directs = {}) {
    page(name, Draw([&](ui::Canvas &c) { draw(c, model); }), directs);
}

/// La même dans le seul thème id (planches des 28 thèmes, pages_themes.cpp) : <thème>/page-<name>. make construit le
/// dessin une fois le thème en place (un modèle qui lit une couleur de la palette la prend du bon thème)
void page_in(theme::Id id, const char *name, const std::function<Draw()> &make);

/// Deux modèles d'une page (au repos, puis impression en cours : UI-49), dans les 3 thèmes : des points changent dans
/// chaque rectangle de where (l'élément éteint), aucun ailleurs
void only_changes(const Draw &before, const Draw &after, std::initializer_list<Rect16> where);

template <class Model>
void only_changes(void (*draw)(ui::Canvas &, const Model &), const Model &before, const Model &after, std::initializer_list<Rect16> where) {
    only_changes(Draw([&](ui::Canvas &c) { draw(c, before); }), Draw([&](ui::Canvas &c) { draw(c, after); }), where);
}

/// Une planche : des cases légendées, posées de gauche à droite sur l'écran (plusieurs images s'il le faut), sur les
/// deux fonds et dans les 3 thèmes, rendues à la fin de sa portée avec les vérifications 1 à 4, 6 et 7 (5 : listée)
class Planche {
public:
    using Cell = std::function<void(ui::Canvas &, Rect16)>;

    explicit Planche(std::string name);
    ~Planche();
    Planche(const Planche &) = delete;
    Planche &operator=(const Planche &) = delete;

    /// Une case de w × h, sous sa légende
    void cell(std::string label, int w, int h, Cell draw);

private:
    struct Item {
        std::string label;
        Rect16 rect;
        Cell draw;
        int sheet;
    };
    std::string name;
    std::vector<Item> items;
    int x, y, row_h, sheet = 0;
};

} // namespace banc
