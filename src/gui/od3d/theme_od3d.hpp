/// @file
/// OneDrop3D : thèmes de l'interface G (Réglages › Interface › Thème). Règles et pièges : doc/od3d/DESIGN.md.
///
/// Un thème = une palette (style::Palette) et, sauf Classique, une illustration de 480 × 320 en 16 couleurs, lue ligne
/// par ligne dans la flash externe (/system/res/od3d/themes/<nom>.art, installée avec les ressources de Prusa). Tout
/// ce qui décrit les thèmes vient de utils/od3d/themes_od3d.py (theme_table_od3d.inc, généré).
///
/// Trois couleurs de la palette sont des clés que le pilote de l'écran remplace par l'illustration :
/// - style::canvas : le fond illustré (accueil) ;
/// - style::glass : une carte de verre posée sur ce fond (l'illustration sous la couleur des cartes) ;
/// - style::tab_bar : la barre d'onglets, verre elle aussi.
/// Tout mélange contre un fond (coins arrondis, lettres, icônes, bobines) passe par under(fond, x, y) : il se fait contre
/// le vrai pixel de l'illustration, jamais contre la couleur clé. Le reste de l'interface (listes, dialogues, réglages)
/// est sur style::screen, uni.
#pragma once

#include "style_od3d.hpp"

#include <array>
#include <cstdint>

namespace od3d::theme {

/// Enregistré (élément « OD3D Theme ») : la table générée garde l'ordre, un thème s'ajoute à la fin
enum class Id : uint8_t {
#define OD3D_THEME_IDS
#include "theme_table_od3d.inc"
#undef OD3D_THEME_IDS
    count,
};

/// Catégories du choix du thème (tuiles)
enum class Category : uint8_t {
#define OD3D_THEME_CATEGORIES
#include "theme_table_od3d.inc"
#undef OD3D_THEME_CATEGORIES
    count,
};

/// La fenêtre de la scène : la case d'aperçu de l'accueil sans vignette montre l'illustration telle quelle (le sujet de
/// chaque illustration y est dessiné ; screen_home_od3d.cpp le vérifie)
#define OD3D_THEME_SCENE
#include "theme_table_od3d.inc"
#undef OD3D_THEME_SCENE

struct Theme {
    const char *name; ///< msgid anglais (translated) ou nom d'écurie, de pilote, affiché tel quel
    bool translated;
    Category category;
    const char *art; ///< illustration (fichier art/<art>.art), nullptr : aucune (Classique)
    uint8_t band; ///< tuile du choix du thème : son bandeau commence à cette ligne de la scène (le sujet)
    style::Palette palette;
};

const Theme &get(Id id);

/// Valeur enregistrée → thème (hors bornes : Classique)
Id from_stored(uint8_t value);

/// Thèmes d'une catégorie, dans l'ordre de la table ; renvoie leur nombre
size_t in_category(Category category, std::array<Id, size_t(Id::count)> &out);

/// Met en place le thème : palette de style::, illustration, couleurs clés ; change generation. Les fenêtres déjà
/// construites gardent leurs couleurs : l'appelant reconstruit l'écran (od3d::apply_theme, screen_themes_od3d.hpp)
void apply(Id id);

/// Change à chaque apply() : un écran construit sous un autre numéro se reconstruit, une clé de dessin gardée
/// (chrome::kept) n'est plus valable
inline uint32_t generation = 0;

/// Dossier des illustrations (les tests en écrivent une ailleurs)
inline const char *art_dir = "/system/res/od3d/themes";

/// Une illustration est à l'écran (sinon les clés ne sont pas remplacées : couleurs unies)
bool active();

/// La couleur réellement montrée en (x, y) pour la couleur nominale back : l'illustration (canvas), le verre (glass,
/// tab_bar) ou back elle-même. Seul point d'entrée des mélanges contre un fond.
Color under(Color back, int x, int y);

/// back est une couleur clé du thème actif
bool is_key(Color back);

/// Pilote de l'écran : une bande (b, g, r par pixel, ligne après ligne) de la couleur clé key
void fill(uint8_t *out, Rect16 band, Color key);

/// Pilote de l'écran, tampon emprunté (textes, rectangles arrondis) : s'il a été rempli avec une couleur clé (note_glyphs,
/// note_colors), remplace ses pixels de couleur clé par ce qu'il y a dessous et refait l'anticrénelage du texte contre
/// lui ; sinon ne regarde aucun pixel. Les dessins calculés pixel par pixel (draw_pixels, images) ne passent pas par
/// ici : ils mélangent déjà contre under() (doc/od3d/DESIGN.md).
void patch(uint8_t *buffer, Rect16 rect);

/// Le tampon contient des lettres (16 niveaux de couverture : natives, de bg à fg)
void note_glyphs(Color bg, Color fg, const uint32_t (&natives)[16]);
/// Le tampon a été rempli avec ces couleurs (draw_rounded_rect)
void note_colors(Color a, Color b, Color c);
/// Le tampon est emprunté par quelqu'un d'autre : plus rien de noté
void forget_glyphs();

} // namespace od3d::theme
