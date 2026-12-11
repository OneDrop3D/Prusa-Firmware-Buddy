/// @file
/// OneDrop3D (refonte de l'interface, PLAN_2026-12-10_interface.md §3.3, §3.6, §7.5) : le moteur par bandes à l'écran.
/// Un écran migré (PageScreen) ou une feuille (Sheet) ne peint que par ui::render, dans son draw(), fil de l'interface :
/// - ce qui change est « marqué » (mark) ; au dessin suivant chaque rectangle marqué est recomposé depuis le fond et part
///   d'un seul flux (une fenêtre de l'écran) ;
/// - les cibles (Zone) ne peignent rien : elles prennent le focus et le toucher, et marquent leur rectangle quand leur
///   état change ;
/// - toute autre fenêtre enfant (courbe, vignette) est une fenêtre directe : peinte après le flux, comme aujourd'hui.
/// Rien n'est peint quand l'écran dort ni pendant un changement d'écran : gui_redraw() n'appelle pas Screens::Draw(). Le
/// noir du changement de page (transition_od3d.hpp) entoure déjà le premier dessin. Le Frame d'un dessin garde la
/// réserve du tas (16 Ko, 32 Ko pendant un transfert réseau, canvas_fw_od3d.cpp) ; sans place : chemins lents, mêmes points.
#pragma once

#include "canvas_od3d.hpp"
#include "ui_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <cstdint>
#include <IDialog.hpp>

namespace od3d::ui {

/// La sortie sur l'écran : ili9488_draw_bands (même signature). Seulement depuis un draw() : le pilote veut le fil de
/// l'interface et son tampon libre
extern const Sink screen_sink;

/// La fonction typée d'une page, draw_x(Canvas &, const XModel &), vue comme une Paint : ui::paint<XModel, draw_x>
template <class Model, void (*draw)(Canvas &, const Model &)>
void paint(Canvas &c, const void *model) {
    draw(c, *static_cast<const Model *>(model));
}

/// Ce qui porte des cibles (PageScreen, Sheet) : le tag de la cible qui a le focus, les rectangles à recomposer
class Targets {
public:
    /// À recomposer au prochain dessin (8 rectangles ; au-delà : leur enveloppe). Ignoré pendant un dessin : ce qu'un
    /// dessin invalide, il le repeint lui-même
    void mark(Rect16 r);
    uint8_t focus() const { return focus_; }
    /// Octets du Frame du dernier flux (0 : pas de place au tas, chemins lents)
    size_t last_frame() const { return last_frame_; }

protected:
    /// Recompose et envoie chaque rectangle marqué qui ne coupe pas keep_out (les autres attendent), puis dessine les
    /// fenêtres de first à la fin de la liste, repeintes là où le flux est passé (toutes si whole)
    void flush(Paint paint, const void *model, Rect16 keep_out, window_t *first, bool whole);

    friend class Zone;
    std::array<Rect16, 8> marks_ {};
    uint8_t marked_ = 0;
    uint8_t focus_ = no_focus;
    bool drawing_ = false;
    size_t last_frame_ = 0;
    Rect16 bounds_ = style::screen_rect; ///< ce que la fonction de dessin peint : une marque y est coupée
};

/// Cible invisible : elle prend le focus de la molette et le toucher, elle ne peint rien. Quand son état change (focus,
/// active, déplacée), elle marque son rectangle : la page le recompose. Parent : un PageScreen ou une Sheet.
class Zone : public window_t {
public:
    /// rect de la fenêtre = style::with_ring(body)
    template <class Owner>
    Zone(Owner *owner, Rect16 body, uint8_t tag)
        : Zone(owner, *owner, body, tag) {}

    /// Inactive : plus ciblable ; si elle avait le focus, il passe à la voisine
    void enable(bool set);
    void move(Rect16 body);

    const uint8_t tag;

protected:
    void draw() override {} ///< rien à peindre
    void invalidate(Rect16 rect) override; ///< marque son rect (ou sa part de rect) sur la page
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override; ///< clic ou toucher : CHILD_CLICK + tag au parent

private:
    Zone(window_t *parent, Targets &targets, Rect16 body, uint8_t tag);
    Targets &targets;
};

/// Base d'un écran migré. Il garde od3d::Screen dessous (thème, retour, alertes, appui long). L'écran dérivé pose ses
/// Zone dans l'ordre de la molette, remplit son modèle et appelle mark() de ce qui change.
///
/// Un vrai écran (gabarit du §3.9 : `Header header;` en premier membre, `TabBar tabs;` en dernier) passe
/// area = style::page_area : sa page ne peint que le contenu, l'en-tête et les onglets restent leurs propres fenêtres
/// (od3d::Header, od3d::TabBar ; un élément déjà à l'écran n'est pas repeint, chrome::kept). Un dessin entier se fait
/// alors comme draw_whole (widgets_od3d.hpp) : de haut en bas, chaque fenêtre hors de la page et le fond entre elles, la
/// page d'un seul flux à sa place. Un dialogue refermé sur l'en-tête ou les onglets donne un dessin entier.
class PageScreen : public Screen, public Targets {
public:
    /// L'écran courant est un écran migré : une fenêtre fermée sur lui ne doit pas repeindre sa place elle-même
    /// (frost::close() ne connaît que les fenêtres), la page la recompose
    static bool is_current_page();

protected:
    /// page_chrome : le Chrome du modèle, où focus() est écrit avant chaque dessin ; nullptr : le modèle garde le sien.
    /// area : ce que la page peint (style::page_area pour un écran à en-tête et onglets ; tout l'écran par défaut)
    PageScreen(bool has_back, Paint paint, const void *model, Chrome *page_chrome, Rect16 area = style::screen_rect);
    ~PageScreen();

    /// 1) render() de chaque rectangle marqué (tout l'écran s'il est à repeindre en entier ; un rectangle qui coupe un
    /// dialogue ouvert attend sa fermeture) 2) les fenêtres directes qu'ils coupent 3) les dialogues
    void draw() override;

    Paint paint;
    const void *model;
    Chrome *page_chrome;

private:
    void draw_whole_page(); ///< dessin entier d'un écran dont la page n'est pas tout l'écran
};

/// Base d'une feuille (§3.6) : un dialogue dont le dessin est un flux. Sa zone est recomposée d'un seul flux : la page
/// dessous (under, coupée à sheet_above : les coins laissent voir la vraie page ; nullptr : le fond de page), puis la
/// feuille (paint : ui::sheet(), puis ses boutons). Fermer : un bouton (CHILD_CLICK, à traiter par la classe dérivée),
/// l'appui long, le balayage ou un toucher au-dessus de la feuille (on_dismiss). Feuille bloquante : la construire, puis
/// od3d::loop_until_closed_or_fsm() ; sur un écran dont l'appui long a une action (accueil), la remplacer le temps de
/// la feuille (open_sheet, spool_sheet_od3d.cpp).
class Sheet : public IDialog, public Targets {
protected:
    Sheet(SheetSize size, Paint paint, const void *model, Paint under = nullptr, const void *under_model = nullptr);

    void draw() override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;
    Rect16 get_rect_for_touch() const override; ///< tout l'écran : un toucher au-dessus de la feuille arrive ici
    virtual void on_dismiss(); ///< par défaut : fermer

private:
    static void compose(Canvas &c, const void *sheet);
    Paint paint_;
    const void *model_;
    Paint under_;
    const void *under_model_;
    SheetSize size_;
};

} // namespace od3d::ui
