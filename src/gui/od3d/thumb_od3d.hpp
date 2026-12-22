/// @file
/// OneDrop3D (images du 22/12, « les images ne chargent pas en même temps que la page ») : la fenêtre d'image d'un G-code
/// (grille, accueil, « Avant l'impression »). Un seul chemin : l'image préparée d'avance en mémoire externe (thumb_prep)
/// est dessinée dans le flux de la page. Pas encore prête : la page montre le puits vide ; pas de vignette : l'icône.
#pragma once

#include "page_screen_od3d.hpp"
#include "thumb_store_od3d.hpp"

namespace od3d {

class Thumb : public ui::Direct {
public:
    /// rounded : ses coins sont ceux de sa case (« Avant l'impression » : l'image la remplit)
    template <class Owner>
    Thumb(Owner *owner, Rect16 rect, ThumbSize size, bool rounded = false)
        : ui::Direct(owner, rect)
        , size(size)
        , rounded(rounded) {}

    /// Montre l'image du fichier path daté time. info : ses métadonnées, remplies si elles sont gardées
    void show(const char *path, uint32_t time, print_info::FileInfo *info = nullptr);
    void hide() { key = 0; }

    /// LOOP : vrai si l'on sait maintenant ce que devient l'image attendue (là, ou pas de vignette) : la page recompose sa
    /// carte, l'image dedans
    bool refresh(print_info::FileInfo *info = nullptr);

    /// Pas d'icône : l'image couvre la case, ou arrive
    bool waiting() const { return key && state != thumb_store::State::no_image; }
    /// Elle reste à préparer (thumb_prep::want)
    bool absent() const { return key && state == thumb_store::State::absent; }

protected:
    bool ready() override;
    void unconditionalDraw() override;

    /// L'image dans at, d'une passe ; false : rien dessiné, elle sera regardée de nouveau au LOOP suivant
    bool paint(Rect16 at, uint16_t grey_rows = 0, uint16_t first = 0, uint16_t rows = 0);

private:
    void look(print_info::FileInfo *info);

    uint32_t key = 0; ///< 0 : pas d'image ici
    uint32_t time = 0;
    uint32_t seen = 0; ///< thumb_prep::changes() au dernier regard
    thumb_store::State state = thumb_store::State::absent;
    const ThumbSize size;
    const bool rounded;
};

/// Date d'un G-code, pour la clé de son image : celle qu'un écran vient de donner (remember_time), sinon celle de la liste de
/// la clé, sinon read_time(). 0 : inconnue
uint32_t file_time(const char *path);
void remember_time(const char *path, uint32_t time);

/// Celle qu'un écran a donnée, si le réseau n'a rien changé sur la clé depuis ; 0 sinon
uint32_t remembered_time(const char *path);

/// Sa date lue sur la clé (une recherche dans le dossier, 12 à 40 ms pour 40 fichiers) ; 0 : illisible
uint32_t read_time(const char *path);

} // namespace od3d
