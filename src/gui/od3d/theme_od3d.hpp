/// @file
/// OneDrop3D : thèmes de l'interface G (Réglages › Interface › Thème). Règles et pièges : doc/od3d/DESIGN.md.
///
/// Un thème = une palette (style::Palette) et, sauf Classique, une illustration de 480 × 320 en 256 couleurs, codée par
/// plages ligne par ligne, dans la flash externe (/system/res/od3d/themes/<nom>.art, installée avec les ressources de
/// Prusa). Tout ce qui décrit les thèmes vient de utils/od3d/themes_od3d.py (theme_table_od3d.inc, généré).
///
/// Quatre couleurs de la palette sont des clés que le pilote de l'écran remplace :
/// - style::canvas : le fond illustré (accueil) ;
/// - style::glass : une carte de verre posée sur ce fond (l'illustration sous la couleur des cartes) ;
/// - style::tab_bar : la barre d'onglets de l'accueil, verre elle aussi ;
/// - style::screen : le fond des autres pages, un dégradé vertical calculé ligne par ligne, sans lecture de fichier.
/// Tout mélange contre un fond (coins arrondis, lettres, icônes, bobines) passe par under(fond, x, y) : il se fait contre
/// le vrai pixel, jamais contre la couleur clé.
///
/// Vitesse (retour du 08/12 au soir : l'accueil se redessinait par morceaux pendant 2,5 s) : l'illustration n'est plus lue
/// ligne par ligne. Le temps d'un dessin, un tampon pris au tas (rendu par release()) garde ses couleurs, la table de
/// ses lignes et une fenêtre de lignes codées, lue d'un bloc ; une ligne décodée sert à tous les éléments qui la touchent.
#pragma once

#include "style_od3d.hpp"

#include <array>
#include <cstdint>
#include <cstring>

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

/// Part des cartes (verre) et de la barre d'onglets mélangée à l'illustration, sur 256
#define OD3D_THEME_WEIGHTS
#include "theme_table_od3d.inc"
#undef OD3D_THEME_WEIGHTS

struct Theme {
    const char *name; ///< msgid anglais (translated) ou nom d'écurie, de pilote, affiché tel quel
    bool translated;
    Category category;
    const char *art; ///< illustration (fichier art/<art>.art), nullptr : aucune (Classique)
    uint8_t center; ///< milieu du sujet dans la vignette : une case étroite du choix du thème se coupe autour de lui
    style::Palette palette;
    Color page_top, page_bottom; ///< dégradé du fond des pages (style::screen) ; égaux : fond uni (Classique)
};

const Theme &get(Id id);

/// Valeur enregistrée → thème (hors bornes : Classique)
Id from_stored(uint8_t value);

/// Thèmes d'une catégorie, dans l'ordre de la table ; renvoie leur nombre
size_t in_category(Category category, std::array<Id, size_t(Id::count)> &out);

/// Met en place le thème : palette de style::, illustration, couleurs clés ; change generation. Les fenêtres déjà
/// construites gardent leurs couleurs : l'appelant reconstruit l'écran (od3d::apply_theme, screen_themes_od3d.hpp)
void apply(Id id);

/// Thème personnel (feature/od3d/theme_perso_od3d.hpp, doc/od3d/THEME_PERSO.md), déjà vérifié : son nom, sa palette, son
/// dégradé, et la place de ses images .art dans son fichier (0 : absente)
struct External {
    std::array<char, 32> name {};
    style::Palette palette;
    Color page_top, page_bottom;
    std::array<char, 96> path {};
    uint32_t art = 0, boot = 0, tile = 0, tile_size = 0;
};

/// Comme apply(Id), pour un thème personnel (la copie est gardée)
void apply(const External &theme);

/// Le thème en place : le personnel après apply(External), sinon celui de la table
const Theme &now();

/// Le thème en place est personnel
bool external();

/// Écran de démarrage du firmware (screen_splash.cpp) : true met en place l'image de démarrage du thème (celle du fichier
/// d'un thème personnel, sinon son illustration) à la place de l'illustration, false remet l'illustration ; rend vrai si
/// une image est en place (un fill_rect de style::canvas la montre alors)
bool boot_art(bool on);

/// Change à chaque apply() : un écran construit sous un autre numéro se reconstruit, une clé de dessin gardée
/// (chrome::kept) n'est plus valable
inline uint32_t generation = 0;

/// Dossier des illustrations (les tests en écrivent une ailleurs)
inline const char *art_dir = "/system/res/od3d/themes";

/// Une illustration est à l'écran (sinon les clés canvas, glass et tab_bar ne sont pas remplacées : couleurs unies)
bool active();

/// Fin d'un dessin (Screens::Draw, Screens::Loop) : rend au tas le tampon de l'illustration (20 ou 12 Ko pris en gardant
/// 32 Ko libres, 6 ou 2 Ko en gardant 16 Ko : il vit moins de 0,3 s). Sans place au tas pour lui, chaque ligne se lit
/// seule jusqu'au prochain release() : plus lent, mêmes pixels.
void release();

/// Lectures de l'illustration dans la flash externe, cumulées depuis le démarrage (perf_od3d : OD3D_UI.CSV)
struct Reads {
    uint32_t count = 0;
    uint32_t bytes = 0;
};
inline Reads reads;

/// Décode une ligne codée par plages (in, n octets) en w indices ; une ligne abîmée finit à l'indice 0. Renvoie les octets
/// lus.
size_t unpack_row(const uint8_t *in, size_t n, uint8_t *out, size_t w);

/// Le même décodage, au fil de morceaux : feed() autant de fois que voulu, puis finish()
class Unpack {
public:
    Unpack(uint8_t *out, size_t w)
        : out(out)
        , w(w) {}
    /// Rend les octets pris (moins que n quand la ligne est pleine)
    size_t feed(const uint8_t *in, size_t n);
    void finish();

private:
    uint8_t *out;
    size_t w;
    size_t x = 0;
    uint16_t literal = 0; ///< indices tels quels encore à copier
    uint16_t repeat = 0; ///< fois où l'octet suivant se répète
};

/// Vignettes du choix du thème (tiles.art dans art_dir, un seul fichier) : la scène de chaque thème illustré en
/// tile_w × tile_h, même codage que les illustrations. En-tête "OD3V", version 1, nombre de thèmes n, largeur, hauteur,
/// puis n + 1 positions u32 (une vignette va de la sienne à la suivante ; vide : pas de vignette, Classique)
inline constexpr uint16_t tile_w = 220, tile_h = 94;

/// Une vignette, lue au fil de son dessin : 2,7 Ko du tas au lieu de ses 6 à 20 Ko (le fichier reste ouvert jusqu'à release() : une
/// page de tuiles l'ouvre une fois). Sans fichier ni place au tas : !ok(), l'appelant montre les couleurs du thème.
class Tile {
public:
    explicit Tile(Id id);
    /// Vignette d'un thème personnel : size octets à from dans le fichier path (rien si size vaut 0)
    Tile(const char *path, uint32_t from, uint32_t size);
    ~Tile();
    Tile(const Tile &) = delete;
    Tile &operator=(const Tile &) = delete;

    bool ok() const {
        return block != nullptr;
    }
    /// Elle est là, et le point (x, y) est dedans
    bool has(int x, int y) const {
        return block && x >= 0 && x < tile_w && y >= 0 && y < tile_h;
    }

    /// La ligne y, qu'elle a (has) : la couleur de chaque point, en indice de palette() ; une ligne décodée à la fois : aller de haut
    /// en bas
    const uint8_t *row(int y) {
        if (block->line_y != y) {
            read_line(y);
        }
        return block->line.data();
    }
    /// Ses couleurs : rouge, vert, bleu
    const uint8_t *palette() const {
        return block->rgb.data();
    }
    /// Le point (x, y), qu'elle a
    Color at(int x, int y) {
        const uint8_t *const c = palette() + 3 * row(y)[x];
        return Color::from_rgb(c[0], c[1], c[2]);
    }

private:
    struct Block {
        uint32_t data; ///< début des lignes codées dans le fichier
        uint32_t from = 0, to = 0; ///< octets des lignes codées présents dans window
        uint16_t colors;
        int16_t line_y = -1;
        std::array<uint32_t, tile_h + 1> rows; ///< début de chaque ligne codée, puis leur taille totale
        std::array<uint8_t, 3 * 256> rgb;
        std::array<uint8_t, tile_w> line; ///< indices de la ligne line_y
        std::array<uint8_t, 1280> window; ///< un ou deux blocs de 512 octets, après la fin de la ligne d'avant
    };
    void load(int file, uint32_t from, uint32_t to);
    void read_line(int y);
    Block *block = nullptr;
    int fd = -1;
    int own_fd = -1; ///< le fichier d'un thème personnel, refermé avec elle
};

#ifdef UNITTESTS
/// Tas libre vu par le tampon de l'illustration (les tests en manquent exprès)
inline size_t test_heap_free = SIZE_MAX / 2;
/// Un transfert réseau en cours : seule la réserve de 32 Ko vaut
inline bool test_transfer = false;
#endif

/// La couleur réellement montrée en (x, y) pour la couleur nominale back : l'illustration (canvas), le verre (glass,
/// tab_bar) ou back elle-même. Seul point d'entrée des mélanges contre un fond.
Color under(Color back, int x, int y);

/// back est une couleur clé du thème actif
bool is_key(Color back);

/// Pilote de l'écran, après une image calculée (draw_pixels) : un pixel resté d'une couleur clé (un coin mélangé contre
/// style::screen sans under()) devient ce qu'elle montre là, comme un aplat de cette couleur
void finish(uint8_t *buffer, Rect16 rect);

/// Pilote de l'écran : une bande (b, g, r par pixel, ligne après ligne) de la couleur clé key
void fill(uint8_t *out, Rect16 band, Color key);

/// n points d'une seule couleur (b, g, r) : huit points par six mots de 32 bits alignés, les bords octet par octet
inline void flat(uint8_t *p, int n, Color c) {
    using Word [[gnu::may_alias]] = uint32_t;
    const uint32_t bgr = c.b | uint32_t(c.g) << 8 | uint32_t(c.r) << 16;
    const uint32_t w0 = bgr | bgr << 24, w1 = bgr >> 8 | bgr << 16, w2 = bgr >> 16 | bgr << 8;
    for (; n > 0; --n, p += 3) {
        for (; n >= 8 && uintptr_t(p) % 4 == 0; n -= 8, p += 24) {
            Word *const w = reinterpret_cast<Word *>(p);
            w[0] = w0;
            w[1] = w1;
            w[2] = w2;
            w[3] = w0;
            w[4] = w1;
            w[5] = w2;
        }
        if (!n) {
            return;
        }
        p[0] = c.b;
        p[1] = c.g;
        p[2] = c.r;
    }
}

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
