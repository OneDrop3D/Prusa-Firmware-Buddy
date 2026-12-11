/// @file
/// OneDrop3D (F1, interface G) : briques communes de nos écrans (SPEC_G.md §1) — base d'écran, en-tête,
/// barre d'onglets, cartes, bobines, températures. Chaque élément actif se touche et se choisit à la molette
/// (ordre de la molette = ordre de construction ; clic = toucher ; appui long = retour sur les sous-écrans).
#pragma once

#include "island_face_od3d.hpp"
#include "spool_draw.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstddef>
#include <new>
#include <optional>
#include <span>
#include <raster_opfn.hpp>
#include <ScreenFactory.hpp>
#include <ScreenHandler.hpp>
#include <screen.hpp>
#include <text_roll.hpp>
#include <window_icon.hpp>
#include <window_text.hpp>

namespace od3d {

/// Emplacement du MMU tel qu'affiché
struct Slot {
    spool::Look look; ///< bobine sans couleur : emplacement vide ou inutilisable
    std::array<char, 8> material {}; ///< nom de la matière, « - » sans bobine
    bool loaded = false; ///< chargé dans la buse
    bool enabled = false; ///< utilisable (sans MMU activé, seul le premier l'est)
    bool low = false; ///< reste sous le seuil d'alerte de fin (F13)

    static Slot read(uint8_t index);
    bool operator==(const Slot &) const = default;
};

// ---- Dessin ----
// Chaque pixel est peint une fois, sans effacement préalable : c'est ce qui évite les clignotements, et l'écran (SPI à
// 3 octets par pixel) est lent. Un élément repeint tout son rect ; l'écran ne peint que ce qui reste entre eux.

/// Rects qu'un contenu peint lui-même en entier, relevés sans rien peindre : un corps n'est alors peint qu'autour d'eux,
/// et chaque pixel une fois (au focus, une carte repeinte unie puis son contenu faisait clignoter le texte)
struct Parts {
    std::array<Rect16, 12> rects;
    uint8_t n = 0;
    bool full = false; ///< trop de morceaux : le corps entier, puis le contenu par-dessus (comme avant)

    std::span<const Rect16> span() const {
        return full ? std::span<const Rect16>() : std::span<const Rect16>(rects.data(), n);
    }
};

/// Tant qu'il existe, draw_text, draw_icon, draw_spool, draw_temps et noted() notent leur rect dans parts au lieu de peindre
class Record {
public:
    explicit Record(Parts &parts);
    ~Record();

private:
    Parts *was;
};

/// rect qu'un contenu va peindre en entier : noté pendant un Record (true : ne rien peindre), false sinon
bool noted(Rect16 rect);

/// La marge de 2 px autour du corps (ancienne place de l'anneau de focus), au fond back, sans toucher au corps ni à parts
void draw_margin(Rect16 outer, Color back, std::span<const Rect16> parts = {});

/// Rectangle arrondi avec un contour de border_w px, d'une seule passe : les coins du contour suivent l'arrondi (deux
/// rectangles arrondis emboîtés débordaient aux coins) ; hors de l'arrondi, la couleur back. Rien sous parts, que le
/// contenu peint lui-même (style::for_each_frame_piece).
void draw_rounded_frame(Rect16 rect, Color back, Color border, Color fill, uint8_t radius, uint8_t border_w, std::span<const Rect16> parts = {});

/// draw_rounded_frame() d'un élément (puces, choix, danger) : outer comprend sa marge de 2 px, peinte au fond back
void draw_frame(Rect16 outer, Color back, Color border, Color fill, uint8_t radius, uint8_t border_w, std::span<const Rect16> parts = {});

/// Une ligne de texte dans rect, fond repeint ; ce qui dépasse est coupé
void draw_text(Rect16 rect, const string_view_utf8 &text, Font font, Color fg, Color bg, Align_t align = Align_t::LeftCenter());

/// Icône sur un fond uni ; swap_bw = noire au lieu de blanche (sur l'orange), shadow = atténuée
void draw_icon(point_i16_t at, const img::Resource &icon, Color bg, ropfn rop = {});

/// Bobine de diamètre d, coin haut gauche en at, en une image : le carré hors du disque prend la couleur back ;
/// ring (emplacement chargé) : anneau de 2 px autour du disque, l'image fait alors d + 4 px depuis at - 2
void draw_spool(point_i16_t at, const spool::Look &look, uint8_t d, Color back, std::optional<Color> ring = std::nullopt);

/// Fond de frame entre ses fenêtres normales visibles (first à last), qui repeignent chacune tout leur rect
void fill_background(const window_t &frame, window_t *first, window_t *last);

/// draw() d'un cadre G à repeindre en entier : ses fenêtres normales visibles (first à last, qui repeignent chacune tout
/// leur rect) de haut en bas, chacune avec la bande du fond où elle commence (style::paint_top_down), au lieu de tout
/// le fond d'abord. Puis on_background (ce que le cadre peint sur son fond, entre ses fenêtres), puis les dialogues.
/// false si le cadre n'est pas à repeindre en entier : window_frame_t::draw() (seuls les éléments changés).
bool draw_whole(window_frame_t &frame, window_t *first, window_t *last, void (*on_background)(window_frame_t &) = nullptr);

/// Cadre dont gaps_only ne peint que le fond entre ses fenêtres (qui repeignent chacune tout leur rect) : un écran
/// apparaît d'une passe, sans être d'abord effacé ; sinon comme window_frame_t (tout le fond, puis les fenêtres)
class GapFrame : public window_frame_t {
public:
    using window_frame_t::window_frame_t;
    bool gaps_only = false;

protected:
    void draw() override;
};

/// Anneau d'attente (spinner_od3d.hpp) de bord w dans le carré box, au fond bg, l'arc à la position step : tout, ou
/// seulement ce qui a changé depuis la position from (les deux bouts de l'arc)
void draw_spinner(Rect16 box, uint8_t w, uint8_t step, Color bg, std::optional<uint8_t> from = std::nullopt);

// ---- Tampons partagés (RAM statique rendue au tas, 25/11 ; voir widgets_od3d.cpp pour l'exclusivité) ----

/// Le temps d'un dessin : hauteurs par colonne d'une courbe (amortissement, ventilateur, dilatation)
inline constexpr size_t scratch_size = 882;
std::byte *scratch_bytes();

/// Le tampon vu comme un T (tableau d'octets, non initialisé)
template <typename T>
T &scratch_as() {
    static_assert(sizeof(T) <= scratch_size && alignof(T) == 1);
    return *new (scratch_bytes()) T;
}

/// Texte d'une boîte de message tant qu'elle est ouverte (détail et bilan de l'assistant)
inline constexpr size_t message_size = 448;
std::span<char> message_text();

// ---- Navigation ----

/// Ouvre un écran par-dessus l'écran courant
template <class S>
void open_screen() {
    Screens::Access()->Open(ScreenFactory::Screen<S>);
}

/// Ouvre une section (onglet) : la pile redevient [accueil, écran]
template <class S>
void open_section() {
    Screens::Access()->CloseAll(); // avant Open(), qui serait sinon oublié
    open_screen<S>();
}

/// Menu du filament : celui du MMU s'il est actif, celui de Prusa sans MMU s'il est arrêté, rien pendant qu'il démarre ;
/// INDX : celui de Prusa (Charger tout, Décharger tout, Changer tout), après cleaner_ready()
void open_filament_menu();

/// INDX (IF-01) : la garde de l'accueil de Prusa avant un chargement ou un déchargement : nettoyeur de buse non calibré
/// (la purge se place d'après sa calibration), « Calibrez d'abord le nettoyeur », Ok (rien) ou Ignorer (on continue) ;
/// ailleurs, toujours vrai
bool cleaner_ready();

/// Fichiers de la clé USB (rien sans clé : le navigateur de Prusa se refermerait aussitôt)
void open_files();

/// Aperçu des températures (screen_temperatures_od3d.hpp)
void open_temperatures();

// ---- Changement d'écran ----

/// Éléments fixes (retour, températures, onglets) d'un écran G au suivant : chaque écran a les siens, mais celui qui
/// est déjà à l'écran tel quel (même position, même état), laissé par l'écran d'avant, n'est pas repeint. L'en-tête et
/// les onglets ne clignotent plus à chaque page, et il y a moins à dessiner.
namespace chrome {
    enum class Slot : uint8_t {
        back,
        temps,
        tab0, ///< puis un par onglet
        marker = tab0 + 4, ///< trait et repère de la barre d'onglets
        count,
    };

    /// Un écran (pas un dialogue) qui ne peint que le fond entre ses éléments s'annonce à sa construction : seuls ses
    /// éléments peuvent s'épargner un dessin
    void gap_screen(const window_t *screen);

    /// À chaque dessin d'un élément fixe (parent : son écran) : true si c'est son premier dessin et que l'écran le montre
    /// déjà tel quel (clé identique) : rien à peindre. Note ce qui est à l'écran.
    bool kept(Slot slot, uint64_t key, bool first, const window_t *parent);

    /// Clé de ce que l'écran montre à la place de slot, 0 : inconnu
    uint64_t shown(Slot slot);

    /// Rect de l'élément cliqué ou touché qui a changé d'écran (moins d'une seconde avant), vide sinon ; une seule fois.
    /// Le nouvel écran se peint en onde depuis lui (style::paint_from).
    Rect16 take_origin();

    /// L'élément va être repeint, caché ou couvert : l'écran ne le montre plus de façon sûre
    void forget(Slot slot);
    void forget_all();

    /// ScreenHandler, à chaque changement d'écran : avant la destruction de l'ancien (ses éléments fixes restent à l'écran
    /// pour le suivant s'il n'a ni dialogue ni zone à repeindre), puis avant la création du nouveau
    void hand_over(window_frame_t &screen);
    void next_screen();
} // namespace chrome

/// Fond d'un élément posé sur parent : style::canvas si l'écran est illustré (accueil), sinon style::screen. Lu à la
/// construction : un changement de thème reconstruit l'écran (Screens::recreate_current)
Color ground(const window_t *parent);

// ---- Écran ----

/// Bandeau d'un groupe (moteurs du MMU, musique) : fond, titre ; la note de droite est une fenêtre à part (redessinée seule)
class Panel : public window_t {
public:
    Panel(window_t *parent, Rect16 rect, const string_view_utf8 &title);

protected:
    void unconditionalDraw() override;

private:
    string_view_utf8 title;
};

/// Base de nos écrans : fond de la maquette, focus retrouvé au retour d'un sous-écran, appui long = retour
class Screen : public screen_t {
public:
    /// back : style::canvas pour un écran illustré (l'accueil), à passer ici pour que ses éléments le voient
    explicit Screen(bool has_back, Color back = style::screen);

    screen_init_variant GetCurrentState() const override;
    void InitState(screen_init_variant var) override;

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;
    void draw() override; ///< à repeindre en entier : draw_whole(), le fond avec chaque élément
    void unconditionalDraw() override; ///< ce que l'écran peint sur son fond entre ses éléments (rien ici)

private:
    bool has_back;
    uint32_t theme_generation; ///< thème de la construction : un autre thème appliqué depuis reconstruit l'écran
};

// ---- Éléments ----

/// Anneau d'attente G (« Patientez », opération sans avancement connu) à la place du sablier de Prusa : 25 images/s, et
/// à chaque image seuls les deux bouts de l'arc sont repeints. Fond : celui du parent.
class Spinner : public window_t {
public:
    static constexpr uint8_t size = 40;

    Spinner(window_t *parent, point_i16_t at);

protected:
    void unconditionalDraw() override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    txtroll_t tick; ///< tant qu'il en existe un, l'interface envoie TEXT_ROLL toutes les 40 ms : le rythme de l'anneau
    std::optional<uint8_t> drawn; ///< position de l'arc à l'écran
};

/// Élément actif : corps arrondi, plus clair quand il a le focus (style::focused), action au clic ou au toucher.
/// Son rect comprend une marge de 2 px : le créer avec style::with_ring(corps).
class Card : public window_t {
public:
    using Action = void (*)();

    /// body_color, back : COLOR_NONE = sur le fond du parent (lu à la construction), corps de verre sur un fond illustré,
    /// sinon style::surface (doc/od3d/DESIGN.md)
    Card(window_t *parent, Rect16 rect, Action action, Color body_color = COLOR_NONE, Color back = COLOR_NONE, uint8_t radius = style::radius);

protected:
    /// Le rect sans la marge
    Rect16 body() const;

    /// Couleur du corps telle que dessinée (plus claire avec le focus) : le fond du contenu
    Color fill() const;

    /// Redessine le contenu seul, sans repeindre le corps (une valeur a changé : pas de clignotement)
    void invalidate_content();

    /// Contenu, dessiné après le corps (ou seul après invalidate_content) : il repeint tout ce qu'il occupe. Il passe par
    /// draw_text, draw_icon, draw_spool, draw_temps ou noted() : le corps est peint autour (draw_card).
    virtual void draw_content([[maybe_unused]] Rect16 body) {}

    /// Corps (contour de border_w px) et contenu d'une passe : le contenu relevé d'abord (Record), le corps peint autour
    void draw_card(Color border, uint8_t border_w);

    void unconditionalDraw() override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

    /// Son de l'interface au clic (ui_sounds_od3d.hpp) : confirmation sur un bouton d'accent, clic léger au toucher
    virtual void click_sound(bool touch) const;

    Action action;
    Color body_color;
    Color back;
    uint8_t radius;
    bool first_draw = true; ///< pour chrome::kept()
};

/// Bouton « icône au centre », avec un libellé dessous s'il en a un (retour de l'en-tête, « MMU > »)
class IconButton : public Card {
public:
    IconButton(window_t *parent, Rect16 rect, Action action, const img::Resource &icon, const string_view_utf8 &label = {}, Color body_color = COLOR_NONE, uint8_t radius = style::radius);

protected:
    void draw_content(Rect16 body) override;

private:
    const img::Resource &icon;
    string_view_utf8 label;
};

/// Carte « tuile d'icône + titre + sous-titre » (Fichiers, Contrôle, raccourcis)
class IconCard : public Card {
public:
    IconCard(window_t *parent, Rect16 body, Action action, const img::Resource &icon, Color tile, const string_view_utf8 &title, const string_view_utf8 &subtitle);

    void set_subtitle(const string_view_utf8 &set);

protected:
    void draw_content(Rect16 body) override;

private:
    const img::Resource &icon;
    Color tile;
    string_view_utf8 title;
    string_view_utf8 subtitle;
};

/// Buse montrée (en-tête, accueil, Températures, pastille) : celle de la tête prise. INDX sans tête prise (IF-03) : la
/// case « sans outil » de Prusa n'est jamais mise à jour (0 °C) ; la plus chaude des têtes (style::hottest)
struct Nozzle {
    float temp; ///< °C, négative : pas de mesure (« --° »)
    int16_t target;
};
Nozzle nozzle_shown();

/// Températures actuelles en °C entiers (chambre sans capteur : -1), arrondies avec une hystérésis (style::held_degrees)
/// commune à tous les écrans : l'en-tête ne change pas d'un écran à l'autre pour une oscillation de la mesure
struct Temps {
    int16_t nozzle = 0;
    int16_t bed = 0;
    int16_t chamber = -1;

    static Temps read();
    bool operator==(const Temps &) const = default;
};

/// « buse° plateau° chambre° » avec leurs icônes, sur une ligne de 16 px de haut, centrée ou à gauche
void draw_temps(Rect16 rect, const Temps &temps, Color fg, Color bg, bool centered);

/// Carte « Températures » de l'accueil : titre et valeurs actuelles
class TempsCard : public Card {
public:
    TempsCard(window_t *parent, Rect16 body);

protected:
    void draw_content(Rect16 body) override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    Temps temps;
};

/// Alerte non bloquante (RET-22 : une boîte de message ouverte pendant l'impression retardait les dialogues de Prusa) :
/// deux lignes courtes (« Bobine 2 : 48 g », « presque vide ») à la place du titre de l'en-tête, pendant 8 s à partir
/// du premier en-tête qui peut l'écrire en entier (la pastille et le bandeau d'état la retardent). Une nouvelle alerte
/// remplace l'ancienne.
void show_notice(const string_view_utf8 &text);

/// Boucle d'une fenêtre bloquante G (fiche de bobine, éditeur de valeur). DialogHandler::Loop n'y tourne pas : une
/// machine à états de Prusa qui passe au-dessus (M600, fin de bobine, avertissement, erreur du MMU) n'avait pas d'écran
/// tant que la fenêtre restait ouverte (audit I-01). La fenêtre se ferme dès que la machine du dessus change.
void loop_until_closed_or_fsm();

/// Un en-tête est à l'écran : le bandeau d'état y garde une question refermée sans réponse (status_sheet_od3d.hpp)
bool header_shown();

/// La fenêtre qui peint l'en-tête ou la barre d'onglets d'un flux (ui::render), seulement là où ça change ; déjà à
/// l'écran telle quelle (écran d'avant), elle n'est pas renvoyée, sauf kept_part() (chrome::kept)
class ChromeView : public window_t {
public:
    ChromeView(window_t *parent, Rect16 rect, chrome::Slot slot, ui::Paint paint);
    void mark(Rect16 r); ///< à recomposer au prochain dessin
    ui::Ground ground() const; ///< l'illustration sur l'accueil, sinon le dégradé de la page

protected:
    void unconditionalDraw() override;
    void invalidate(Rect16 rect) override; ///< chrome::forget()
    virtual uint64_t key() const = 0; ///< ce qui est dessiné, sans ce que kept_part() recompose
    virtual Rect16 kept_part() const { return {}; } ///< ce qui change d'un écran à l'autre (le titre)

private:
    ui::Paint paint;
    Rect16 dirty;
    chrome::Slot slot;
    bool whole = false;
    bool first_draw = true;
};

/// En-tête de tous nos écrans et des écrans de Prusa (T105, PLAN_2026-12-10_interface.md §3.8) : retour, titre (ou
/// alerte), pastille, températures, réseau, heure, trait ; pendant une opération du filament, le bandeau d'état à la place
/// du titre, de la pastille, des températures, du réseau et de l'heure. Une seule fenêtre le peint (ui::header) ; trois
/// cibles invisibles prennent la molette et le toucher : le retour, puis la pastille ou le bandeau, puis les
/// températures ou « Annuler ».
class Header {
public:
    /// back_action : action du retour à la place de la fermeture de l'écran (menu_back : un menu, dont la ligne « Retour »
    /// prend le balayage). compact : 31 px et sans retour, pour les écrans de Prusa (machines à états) dont le contenu
    /// commence à 32 px ; ses éléments ont la même hauteur que dans l'en-tête de 40 px
    Header(window_t *parent, const string_view_utf8 &title, bool has_back, Card::Action back_action = nullptr, bool compact = false);
    ~Header();

    /// Montre ou cache le retour
    void show_back(bool show);

    /// Change le titre, même s'il est dans le même tampon (menus Prusa)
    void set_title(const string_view_utf8 &text);

    /// L'écran montre lui-même le bandeau d'état (Impression) : l'en-tête garde son titre et ses températures
    void keep_title();

    /// Rien à toucher dans l'en-tête (écran d'une erreur de Prusa : rien ne s'ouvre par-dessus sa machine), ni bandeau
    void set_inert();

private:
    class View final : public ChromeView {
    public:
        View(window_t *parent, Header &owner, Rect16 rect);

    protected:
        void windowEvent(window_t *sender, GUI_event_t event, void *param) override; ///< LOOP : relit l'imprimante
        uint64_t key() const override;
        Rect16 kept_part() const override;

    private:
        static void paint(ui::Canvas &c, const void *view);
        Header &owner;
    };

    /// Une cible : ne peint rien ; son focus et son toucher vont à l'en-tête
    class Target final : public window_t {
    public:
        Target(window_t *parent, Header &owner, uint8_t tag, Rect16 body);
        void enable(bool set); ///< inactive : plus ciblable ; son focus passe à la voisine
        void move(Rect16 body);
        uint8_t tag;

    protected:
        void draw() override {}
        void windowEvent(window_t *sender, GUI_event_t event, void *param) override;
        Rect16 get_rect_for_touch() const override; ///< le retour : style::back_touch (46 × 44)

    private:
        Header &owner;
    };

    ui::HeaderParts parts() const;
    void refresh(bool all); ///< relit l'imprimante (LOOP) : marque ce qui a changé, place les cibles
    void place_targets();
    void activate(uint8_t tag); ///< une cible touchée ou cliquée
    void focus_changed(const Target &target, bool in);

    ui::Chrome chrome;
    Card::Action back_action;
    uint32_t spin_ms = 0;
    uint8_t status_serial = 0;
    bool band_allowed = true; ///< false : keep_title()
    bool inert = false;
    View view;
    Target back;
    Target first; ///< la pastille, ou le bandeau d'état
    Target second; ///< les températures, ou « Annuler » du bandeau
};

/// Retour de l'en-tête d'un menu Prusa : ferme l'écran, ou le dialogue de choix (T102) ; le balayage va à la liste
void menu_back();

/// Barre d'onglets du bas : Accueil, Imprimer, Atelier, Réglages (T105 : une fenêtre la peint d'un flux par ui::tab_bar,
/// une cible invisible par onglet ; déjà à l'écran telle quelle, elle n'est pas renvoyée)
class TabBar {
public:
    enum class Tab : uint8_t {
        home,
        print,
        workshop,
        settings,
    };

    TabBar(window_t *parent, Tab active);

    /// Cachée et inerte : au 1er démarrage, « Choisir la langue » et la configuration de l'imprimante ne mènent nulle part
    /// ailleurs (« Accueil » fermait aussi les écrans de première mise en route empilés dessous)
    void hide();

private:
    class View final : public ChromeView {
    public:
        View(window_t *parent, Tab active);
        uint8_t focus = ui::no_focus; ///< l'onglet ciblé (ui::tag_tab + i)

    protected:
        uint64_t key() const override;

    private:
        static void paint(ui::Canvas &c, const void *view);
        uint8_t tab;
    };

    class Button final : public window_t {
    public:
        Button(window_t *parent, View &view, Tab tab);

    protected:
        void draw() override {}
        void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

    private:
        View &view;
        Tab tab;
    };

    View view;
    Button buttons[4];
};

} // namespace od3d
