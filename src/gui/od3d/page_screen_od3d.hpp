/// @file
/// OneDrop3D (refonte de l'interface, PLAN_2026-12-10_interface.md §3.3, §3.6, §7.5) : le moteur par bandes à l'écran.
/// Un écran migré (PageScreen) ou une feuille (Sheet) ne peint que par ui::render, dans son draw(), fil de l'interface :
/// - ce qui change est « marqué » (mark) ; au dessin suivant chaque rectangle marqué est recomposé depuis le fond et part
///   d'un seul flux (une fenêtre de l'écran) ;
/// - les cibles (Zone) ne peignent rien : elles prennent le focus et le toucher, et marquent leur rectangle quand leur
///   état change ;
/// - toute autre fenêtre enfant (courbe, vignette) est une fenêtre directe : peinte après le flux, comme aujourd'hui.
/// Rien n'est peint quand l'écran dort ni pendant un changement d'écran : gui_redraw() n'appelle pas Screens::Draw(). Le
/// premier dessin d'une page se voit (plus d'extinction, T135) : un seul balayage de haut en bas. Le Frame d'un dessin garde la
/// réserve du tas (16 Ko, 32 Ko pendant un transfert réseau, canvas_fw_od3d.cpp) ; sans place : chemins lents, mêmes points.
#pragma once

#include "canvas_od3d.hpp"
#include "kept_focus_od3d.hpp"
#include "motion_od3d.hpp"
#include "ui_od3d.hpp"
#include "why_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <IDialogMarlin.hpp>
#include <new>

namespace od3d::ui {

/// La sortie sur l'écran : ili9488_draw_bands (même signature). Seulement depuis un draw() : le pilote veut le fil de
/// l'interface et son tampon libre
extern const Sink screen_sink;

/// La fonction typée d'une page, draw_x(Canvas &, const XModel &), vue comme une Paint : ui::paint<XModel, draw_x>
template <class Model, void (*draw)(Canvas &, const Model &)>
void paint(Canvas &c, const void *model) {
    draw(c, *static_cast<const Model *>(model));
}

class Direct;
class Zone;

/// Ce qui porte des cibles (PageScreen, Sheet) : le tag de la cible qui a le focus, les rectangles à recomposer
class Targets {
public:
    ~Targets() {
        motion::forget(this);
        pressing = pressing == this ? nullptr : pressing;
    }
    /// La case que le doigt éclaire s'éteint tout de suite, avant qu'une feuille ne couvre la page (Uncovered)
    static void release();
    /// À recomposer au prochain dessin (8 rectangles ; au-delà : leur enveloppe ; deux qui se coupent : leur enveloppe).
    /// Ignoré pendant un dessin : ce qu'un dessin invalide, il le repeint lui-même
    void mark(Rect16 r);
    /// La cible éclairée : celle sous le doigt, sinon celle de la molette
    uint8_t focus() const { return pressed_ != no_focus ? pressed_ : focus_; }
    /// Octets du Frame du dernier flux (0 : pas de place au tas, chemins lents)
    size_t last_frame() const { return last_frame_; }

    /// UI-49 : un toucher sur une cible éteinte dit pourquoi (Zone::enable) ; vrai si c'en était une
    bool explain_touch(point_ui16_t at) const;
    /// Ce que prend un toucher en at dans frame (la page ou la feuille) : ce qu'il touche, sinon la cible active la plus
    /// proche à touch_slop près ; nullptr : rien, ou une cible éteinte
    window_t *touched(window_frame_t &frame, point_ui16_t at) const;
    /// Ce qui bouge sur la page ou la feuille passe par ses marques
    motion::Owner moves() {
        return { this, [](void *self, Rect16 r) { static_cast<Targets *>(self)->mark(r); } };
    }
    /// w est une cible (Zone) de la page ou de la feuille : pas l'en-tête, pas un onglet
    bool has_zone(const window_t *w) const;

protected:
    /// Recompose et envoie chaque rectangle marqué qui ne coupe pas keep_out (les autres attendent), puis dessine les
    /// fenêtres de first à la fin de la liste, repeintes là où le flux est passé (toutes si whole)
    void flush(Paint paint, const void *model, Rect16 keep_out, window_t *first, bool whole);
    /// Recompose r d'un flux, sauf sous les fenêtres directes prêtes qui le coupent : chacune s'y peint à son tour
    /// (render avec des trous) ; une qui n'a pas pu tout couvrir a ensuite la page dessous
    void render_page(Rect16 r, Paint paint, const void *model);
    /// La fenêtre a été peinte dans un trou par ce dessin : rien à repeindre après le flux
    bool painted_in_hole(const window_t *w) const;
    void forget_holes(); ///< début ou fin d'un dessin
    void press(const Zone &zone, bool on); ///< le doigt est sur elle, ou l'a quittée

    friend class Zone;
    friend class Direct;
    std::array<Rect16, 8> marks_ {};
    uint8_t marked_ = 0;
    uint8_t focus_ = no_focus; ///< celle de la molette
    uint8_t pressed_ = no_focus; ///< celle sous le doigt
    static inline Targets *pressing = nullptr; ///< la page ou la feuille dont une cible est sous le doigt
    bool drawing_ = false;
    bool marker_hides_ = false; ///< une page, une feuille : le repère de la molette s'y éteint (knob_marker_od3d.hpp)
    size_t last_frame_ = 0;
    Rect16 bounds_ = style::screen_rect; ///< ce que la fonction de dessin peint : une marque y est coupée
    Direct *directs_ = nullptr; ///< les fenêtres directes de la page (liste chaînée)
    Zone *zones_ = nullptr; ///< les cibles (liste chaînée) : le toucher d'une cible éteinte
};

/// UI-49 : « Indisponible : impression en cours », dans l'en-tête (show_notice : pas de boîte pendant une impression,
/// RET-22). Ce qui bouge la machine, coupe un moteur ou le MMU, chauffe, refroidit ou efface une mesure est éteint
/// pendant une impression (marlin_client::is_printing() : de la confirmation au départ jusqu'à la fin, pause comprise)
void say_print_lock();

/// Fenêtre directe (vignette) posée sur la page, peinte après son flux. Prête (ready : son image gardée la couvre en
/// entier), le flux saute son rectangle et elle s'y peint à son tour, de haut en bas : rien n'est envoyé dessous avant
/// son image, ni l'aplat ni l'icône d'attente (« le fond qui change »). Pas prête : la page peint dessous (aplat, icône) et
/// elle vient ensuite (lecture par bandes). Parent : un PageScreen.
class Direct : public window_t {
public:
    template <class Owner>
    Direct(Owner *owner, Rect16 rect)
        : Direct(owner, *owner, rect) {}

protected:
    /// Son prochain dessin couvrira tout son rectangle d'une passe, sans lire la clé (image gardée en RAM ou en flash
    /// externe). Appelée seulement quand un flux va passer sur elle
    virtual bool ready() = 0;
    /// À écrire par unconditionalDraw : l'image couvre tout le rectangle (sinon, sous un trou, la page est peinte dessous)
    bool covered = false;

private:
    Direct(window_t *parent, Targets &targets, Rect16 rect);
    friend class Targets;
    Direct *next_direct;
    bool in_hole = false; ///< peinte dans un trou par le dessin en cours
};

/// Cible invisible : elle prend le focus de la molette et le toucher, elle ne peint rien. Quand son état change (focus,
/// active, déplacée), elle marque son rectangle : la page le recompose. Parent : un PageScreen ou une Sheet.
class Zone : public window_t {
public:
    /// rect de la fenêtre = style::with_ring(body)
    template <class Owner>
    Zone(Owner *owner, Rect16 body, uint8_t tag)
        : Zone(owner, *owner, body, tag) {}

    /// Inactive : plus ciblable ; si elle avait le focus, il passe à la voisine. reason : pourquoi, dit à son toucher
    /// (why_od3d.hpp) ; print_lock : éteinte par l'impression
    void enable(bool set, const char *reason = nullptr);
    void enable(bool set, bool print_lock) { enable(set, print_lock ? why::printing : nullptr); }
    void move(Rect16 body);

    const uint8_t tag;

protected:
    void draw() override {} ///< rien à peindre
    void invalidate(Rect16 rect) override; ///< marque son rect (ou sa part de rect) sur la page
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override; ///< clic ou toucher : CHILD_CLICK + tag au parent

private:
    Zone(window_t *parent, Targets &targets, Rect16 body, uint8_t tag);
    friend class Targets;
    friend class PageScreen; ///< la place gardée par tag (GetCurrentState)
    Targets &targets;
    Zone *next_zone;
    const char *reason_ = nullptr;
};

/// Une cible dont le toucher prend plus que son corps (le focus de la molette reste sur le corps) : « Imprimer » de
/// l'accueil, touché sur toute la carte du fichier
class WideZone : public Zone {
public:
    template <class Owner>
    WideZone(Owner *owner, Rect16 body, uint8_t tag, Rect16 touch)
        : Zone(owner, body, tag)
        , touch(touch) {}
    Rect16 get_rect_for_touch() const override { return touch; }

private:
    Rect16 touch;
};

/// Les N cibles d'un écran, posées et retirées dans une boucle : écrites une à une dans son constructeur, chacune coûtait une
/// trentaine d'octets de flash. body(i) : le corps de la cible i ; tag(i) : son tag, i par défaut
template <size_t N>
class Zones {
public:
    template <class Owner, class Body, class Tag = std::identity>
    Zones(Owner *owner, Body body, Tag tag = {}) {
        for (uint8_t i = 0; i < N; ++i) {
            new (begin() + i) Zone(owner, body(i), uint8_t(tag(i)));
        }
    }
    ~Zones() {
        for (size_t i = N; i--;) {
            begin()[i].~Zone();
        }
    }
    Zones(const Zones &) = delete;
    Zones &operator=(const Zones &) = delete;

    static constexpr size_t size() { return N; }
    Zone *begin() { return reinterpret_cast<Zone *>(bytes); }
    Zone *end() { return begin() + N; }
    Zone &operator[](size_t i) { return begin()[i]; }

private:
    alignas(Zone) std::byte bytes[N * sizeof(Zone)];
};

/// Base d'un écran migré. Il garde od3d::Screen dessous (thème, retour, alertes, appui long). L'écran dérivé pose ses
/// Zone dans l'ordre de la molette, remplit son modèle et appelle mark() de ce qui change.
///
/// Un vrai écran (gabarit du §3.9 : `Header header;` en premier membre, `TabBar tabs;` en dernier) passe
/// area = style::page_area : sa page ne peint que le contenu, l'en-tête et les onglets restent leurs propres fenêtres
/// (od3d::Header, od3d::TabBar ; un élément déjà à l'écran n'est pas repeint, chrome::kept). Un dessin entier se fait
/// alors comme draw_whole (widgets_od3d.hpp) : de haut en bas, chaque fenêtre hors de la page et le fond entre elles, la
/// page d'un seul flux à sa place. Un dialogue refermé sur l'en-tête donne un dessin entier ; sur les onglets seulement (une
/// feuille), sa place : la part de la page, puis les onglets (T135).
class PageScreen : public Screen, public Targets {
public:
    /// L'écran courant est un écran migré : une fenêtre fermée sur lui ne doit pas repeindre sa place elle-même
    /// (frost::close() ne connaît que les fenêtres), la page la recompose
    static bool is_current_page();
    /// L'écran courant à sa place (page ou liste, onglets), sous une feuille tirée au doigt ; l'en-tête, qu'aucune feuille ne
    /// couvre, n'y est pas. Une vignette : son icône d'attente
    static void paint_current(Canvas &c);

    /// NAV-18 : une cible de la page est gardée par son tag (au retour, la même, même si une autre s'est allumée ou éteinte
    /// entre-temps) ; ailleurs (en-tête, onglet, fenêtre qui n'est pas une Zone), comme od3d::Screen
    screen_init_variant GetCurrentState() const override;
    void InitState(screen_init_variant var) override;

protected:
    /// page_chrome : le Chrome du modèle, où focus() est écrit avant chaque dessin ; nullptr : le modèle garde le sien.
    /// area : ce que la page peint (style::page_area pour un écran à en-tête et onglets ; tout l'écran par défaut).
    /// ground : Ground::illustration (accueil) pose le fond de l'écran sur l'illustration avant ses fenêtres (l'en-tête et
    /// les onglets en prennent le verre à leur construction)
    PageScreen(bool has_back, Paint paint, const void *model, Chrome *page_chrome, Rect16 area = style::screen_rect, Ground ground = Ground::page);
    ~PageScreen();

    /// 1) render() de chaque rectangle marqué (tout l'écran s'il est à repeindre en entier ; un rectangle qui coupe un
    /// dialogue ouvert attend sa fermeture) 2) les fenêtres directes qu'ils coupent 3) les dialogues
    void draw() override;
    /// Un toucher va à sa cible (touched) sans déplacer le repère de la molette (19/12) ; sur une cible éteinte : la raison
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

    Paint paint;
    const void *model;
    Chrome *page_chrome;

private:
    bool focus_checked_ = false; ///< NAV-3 : le repli du focus de départ n'a lieu qu'au premier LOOP
    void focus_first_zone(); ///< la molette sur la première cible active de la page ; aucune : rien ne change
    void draw_whole_page(); ///< dessin entier d'un écran dont la page n'est pas tout l'écran
    /// dirty ne monte pas au-dessus de la page, et ce qui en sort est couvert par ses fenêtres (les onglets) : elles se
    /// repeignent elles-mêmes, rien à peindre entre elles. Pas en ligne : ses rectangles quittent la pile avant le flux
    [[gnu::noinline]] bool below_covered(Rect16 dirty) const;
    /// Les fenêtres hors de la page qui coupent area, de haut en bas avec le fond entre elles (pas en ligne : ses
    /// rectangles quittent la pile avant le flux de la page)
    [[gnu::noinline]] void draw_outside(Rect16 area, window_t *first, window_t *last);
};

/// Avant qu'une feuille ne couvre la page (sa 1re base : avant qu'elle ne s'inscrive à l'écran) : la case ou la ligne touchée
/// s'éteint et une liste finit de se peindre. Dessous, plus rien ne les redessinerait (« pourquoi la 3 est grise »)
struct Uncovered {
    Uncovered();
    ~Uncovered(); ///< la feuille n'est plus là : la molette revient où elle était, si l'écran ne l'a pas remise lui-même

private:
    KeptFocus kept;
};

/// Base d'une feuille (§3.6) : un dialogue dont le dessin est un flux. Sa zone est recomposée d'un seul flux : la page
/// dessous (under, coupée à sheet_above : les coins laissent voir la vraie page ; nullptr : le fond de page), puis la
/// feuille (paint : ui::sheet(), puis ses boutons). Fermer : un bouton (CHILD_CLICK, à traiter par la classe dérivée),
/// l'appui long, le balayage de côté, la poignée tirée vers le bas ou un toucher au-dessus de la feuille (on_dismiss). Feuille bloquante : la construire, puis
/// od3d::loop_until_closed_or_fsm() ; sur un écran dont l'appui long a une action (accueil), la remplacer le temps de
/// la feuille (open_sheet, spool_sheet_od3d.cpp).
class Sheet : Uncovered, public IDialogMarlin, public Targets { // Marlin : DialogHandler peut en tenir une (DialogWait)
public:
    ~Sheet();
    /// La feuille du dessus ; nullptr : aucune
    static const Sheet *open() { return top_sheet; }
    /// Il faut toucher un de ses boutons : rien d'autre ne la ferme
    bool must_answer() const { return must_answer_; }

protected:
    Sheet(SheetSize size, Paint paint, const void *model, Paint under = nullptr, const void *under_model = nullptr);

    void draw() override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;
    Rect16 get_rect_for_touch() const override; ///< tout l'écran : un toucher au-dessus de la feuille arrive ici
    virtual void on_dismiss(); ///< par défaut : fermer
    bool must_answer_ = false;
    int16_t grab_h_ = style::h_button; ///< hauteur du haut de la feuille par où un doigt la tire

private:
    static void compose(Canvas &c, const void *sheet);
    /// Tirée au doigt (01/01) : l'écran dessous, puis la feuille entière drop_ lignes plus bas
    static void compose_pulled(Canvas &c, const void *sheet);
    static void paint_stack(Canvas &c, const Sheet *sheet); ///< sheet et celles sous elle, à leur place
    void follow_finger(); ///< à chaque tour de l'interface
    void drop(int16_t to); ///< la descendre de to lignes au prochain dessin
    void draw_pulled();

    enum class Contact : uint8_t {
        none,
        grab, ///< posé sur la poignée ou le haut de la feuille, hors d'un bouton
        other,
    };
    Contact contact_ = Contact::none;
    bool pulling_ = false; ///< elle suit le doigt : aucun toucher ni balayage n'agit dedans
    bool springing_ = false; ///< lâchée trop haut pour se fermer : elle remonte
    int16_t drop_ = 0; ///< décalage voulu
    int16_t dropped_ = 0; ///< décalage à l'écran
    uint32_t contact_ms_ = 0;
    uint32_t dropped_ms_ = 0;
    Paint paint_;
    const void *model_;
    Paint under_;
    const void *under_model_;
    SheetSize size_;
    static inline Sheet *top_sheet = nullptr;
    Sheet *below; ///< celle d'avant, sous elle
};

} // namespace od3d::ui
