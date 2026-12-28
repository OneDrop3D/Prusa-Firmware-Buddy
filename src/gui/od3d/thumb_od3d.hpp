/// @file
/// OneDrop3D (images du 22/12, « les images ne chargent pas en même temps que la page ») : la fenêtre d'image d'un G-code
/// (grille, accueil, « Avant l'impression »). Un seul chemin : l'image préparée d'avance en mémoire externe (thumb_prep)
/// est dessinée dans le flux de la page. Pas encore prête : la page montre le puits vide ; pas de vignette : l'icône.
#pragma once

#include "page_screen_od3d.hpp"
#include "thumb_look_od3d.hpp"
#include "thumb_store_od3d.hpp"

namespace od3d {

/// Ce qui distingue un fichier de celui d'avant sous le même nom : la clé de son image, avec son chemin
struct FileStamp {
    uint32_t time = 0; ///< st_mtime ; 0 : inconnue
    uint32_t bytes = 0;
    explicit operator bool() const { return time != 0; }
    bool operator==(const FileStamp &) const = default;
};

class Thumb : public ui::Direct {
public:
    /// rounded : ses coins sont ceux de sa case (« Avant l'impression » : l'image la remplit)
    template <class Owner>
    Thumb(Owner *owner, Rect16 rect, ThumbSize size, bool rounded = false)
        : ui::Direct(owner, rect)
        , at { { .size = size } }
        , rounded(rounded) {}

    /// Montre l'image du fichier path. info : ses métadonnées, remplies si elles sont gardées
    void show(const char *path, FileStamp stamp, print_info::FileInfo *info = nullptr);
    void hide() { at.prep.key = 0; }

    /// Les couleurs des bobines choisies, à la place de celles du trancheur ; repeinte si elles changent
    void set_tint(const ThumbTint &colours);

    /// LOOP : vrai si l'on sait maintenant ce que devient l'image attendue (là, ou pas de vignette) : la page recompose sa
    /// carte, l'image dedans
    bool refresh(print_info::FileInfo *info = nullptr);

    /// Pas d'icône : l'image couvre la case, ou arrive
    bool waiting() const { return at.prep.key && at.state != thumb_store::State::no_image; }
    /// Elle reste à préparer (thumb_prep::want)
    bool absent() const { return at.prep.key && at.state == thumb_store::State::absent; }

protected:
    bool ready() override;
    void unconditionalDraw() override;

    /// L'image dans rect, d'une passe ; false : rien dessiné, elle sera regardée de nouveau au LOOP suivant
    bool paint(Rect16 rect, uint16_t grey_rows = 0, uint16_t first = 0, uint16_t rows = 0);

private:
    struct Prep {
        using State = thumb_store::State;
        uint32_t key = 0; ///< 0 : pas d'image ici
        uint32_t time = 0;
        ThumbSize size;
        bool busy() const;
        uint32_t changes() const;
        State state(print_info::FileInfo *info) const;
    };
    ThumbLook<Prep> at;
    ThumbTint tint;
    const bool rounded;
    uint32_t shown_ms = 0; ///< show(), jusqu'à son image à l'écran (mesure)
};

/// Celle qu'un écran vient de donner (remember_stamp), sinon celle de la liste de la clé, sinon read_stamp()
FileStamp file_stamp(const char *path);
void remember_stamp(const char *path, FileStamp stamp);

/// Celle qu'un écran a donnée, si le réseau n'a rien changé sur la clé depuis ; vide sinon
FileStamp remembered_stamp(const char *path);

/// Lue sur la clé (une recherche dans le dossier, 12 à 40 ms pour 40 fichiers)
FileStamp read_stamp(const char *path);

} // namespace od3d
