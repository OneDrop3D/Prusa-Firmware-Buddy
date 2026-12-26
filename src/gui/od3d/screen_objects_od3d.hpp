/// @file
/// OneDrop3D (interface G) : « Annuler des objets » sur le plan du plateau (retour du 26/11 : « un visuel du plateau et
/// cliquer sur l'objet à enlever, et quand il imprime [...] d'une certaine couleur, quand il est annulé d'une autre »).
/// Ouvert par « Annuler Objet » du menu Paramètres, à la place de la liste de Prusa.
///
/// Chaque objet est à sa place (object_map_od3d.hpp : l'étendue de ses extrusions) : orange pendant qu'il s'imprime,
/// rouge sombre une fois annulé, gris sinon ; l'objet choisi a un cadre blanc. On le choisit au doigt sur le plan, ou par
/// ‹ › (molette) : un objet pas encore imprimé n'a pas de place, mais il se choisit et s'annule par son nom.
/// « Annuler cet objet » demande une confirmation : c'est définitif.
#pragma once

#include "page_objects_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "widgets_od3d.hpp"

#include <feature/od3d/object_map_math_od3d.hpp>
#include <feature/od3d/object_map_od3d.hpp>

#include <array>
#include <utility>

namespace od3d {

/// Plan du plateau (fenêtre directe, dans un trou du flux de la page), d'une passe (rien ne clignote quand l'objet en cours
/// change) ; le numéro des objets assez grands par-dessus
class ObjectMap final : public ui::Direct {
public:
    struct Item {
        object_map::Px rect; ///< sur le plan ; w == 0 : pas de place connue
        ObjectState state = ObjectState::waiting;
        bool operator==(const Item &) const = default;
    };
    struct View {
        std::array<Item, object_map::max_objects> items {};
        uint8_t count = 0; ///< objets suivis (les 16 premiers)
        int16_t selected = -1;
        bool operator==(const View &) const = default;
    };

    explicit ObjectMap(ui::PageScreen *screen);

    /// Ce qu'il faut dessiner ; ne redessine que si ça change
    void set(const View &view);

    /// L'objet sous le point touché (coordonnées de l'écran), -1 sinon
    int hit(point_ui16_t p) const;

protected:
    void unconditionalDraw() override;
    bool ready() override { return true; } ///< elle couvre toujours tout son rectangle

private:
    View view;
};

/// « Annuler des objets » (page_objects_od3d.hpp) : le plan, l'objet choisi, ‹ ›, « Annuler cet objet », les onglets.
/// Une cible (ui::Zone) par bouton ; le plan est touché directement (TOUCH_CLICK lu par l'écran)
class ScreenObjects final : public ui::PageScreen {
public:
    ScreenObjects();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenObjects(std::index_sequence<I...>);

    void update();

    Header header;
    ObjectMap map;
    ui::Zone zones[ObjectsModel::tags]; ///< ‹, ›, « Annuler cet objet » : l'ordre de la molette
    TabBar tabs;
    ObjectsModel model;
    std::array<char, 40> label {}; ///< « 3 · Nom » de l'objet choisi
    uint32_t updated_ms = 0;
};

} // namespace od3d
