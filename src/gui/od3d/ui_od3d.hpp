/// @file
/// OneDrop3D (refonte de l'interface, PLAN_2026-12-10_interface.md §3.4 à §3.8) : les composants. Chacun est une
/// fonction pure `ui::xxx(Canvas &, Rect16 corps, const XxxSpec &, State)` qui peint par le Canvas (canvas_od3d.hpp),
/// jamais par display:: : elle ne garde rien d'un appel au suivant et sort tout de suite si son corps ne coupe pas la
/// bande (elle est appelée jusqu'à 160 fois par page). Mode d'emploi pour écrire une page : doc/od3d/STYLE.md ;
/// exemples complets : page_demo_od3d.cpp.
///
/// Règles (§3.4) : un composant reçoit un rectangle, une …Spec et un State ; ni couleur ni rayon (un aspect Look, un ton
/// Tone, une teinte de tuile style::tile*, et dans un puits la couleur d'une courbe) ; un texte tient, se replie (fit)
/// ou finit par « ... », jamais coupé net ; une …Spec ne contient que des ui::Text, des pointeurs et des octets.
#pragma once

#include "canvas_od3d.hpp"
#include "island_face_od3d.hpp"
#include "layout_od3d.hpp"
#include "style_od3d.hpp"

#include <array>
#include <cstdint>
#include <img_resources.hpp>
#include <optional>
#include <span>
#include <string_view>

// N_() : une page écrit ui::tr(N_("Files")). Le banc d'images (UNITTESTS) n'inclut pas i18n.h : ses macros
// textdomain() et sa déclaration de gettext() se heurtent à <libintl.h>, que libstdc++ inclut avec <locale> (Catch2)
#ifdef UNITTESTS
    #ifndef N_
        #define N_(String) String
    #endif
#else
    #include <i18n.h>
#endif

namespace od3d::spool {
struct Look;
}

namespace od3d::ui {
using style::Tone;

/// _(msgid).copyToRAM(out) en un seul appel ; rend les octets écrits, sans le '\0'
size_t copy_tr(std::span<char> out, const char *msgid);
/// Un texte à % : un ou deux nombres, ou un texte (63 octets au plus)
size_t copy_tr(std::span<char> out, const char *msgid, int value);
size_t copy_tr(std::span<char> out, const char *msgid, int first, int second);
size_t copy_tr(std::span<char> out, const char *msgid, const char *text);

// ---- Aspects, états, peau (§3.4) ----

/// L'aspect d'un corps : LA table des couleurs est dans skin()
enum class Look : uint8_t {
    card, ///< carte, tuile, ligne, bouton neutre posé sur la page (verre sur l'illustration)
    raised, ///< bouton secondaire, bouton posé sur une carte ou une feuille
    primary, ///< l'action principale : une par page, en bas à gauche
    outline, ///< Annuler, Fermer, action de repli : contour line de 1 px, sans corps
    selected, ///< choix courant : fond choice + contour accent de 2 px (choix B : encoche, style::Choices)
    warning, ///< à faire, bientôt vide : contour warning de 2 px
    danger, ///< arrêter, effacer : contour danger de 2 px
    well, ///< puits (image, courbe, plan) : jamais actif
};

struct State { // un octet : deux passaient par la pile à chaque appel
    bool focused : 1 = false; ///< ciblé par la molette : le corps un ton plus clair, sans anneau
    bool disabled : 1 = false; ///< inactif : textes éteints, icône atténuée ; jamais caché
};

inline constexpr uint8_t no_focus = 0xff;

/// L'état du composant de numéro tag quand la cible focus a le focus (focus : Chrome::focus)
constexpr State state(uint8_t focus, uint8_t tag, bool enabled = true) {
    return State { .focused = enabled && focus == tag, .disabled = !enabled };
}

/// Couleurs d'un corps et de son contenu, lues au dessin (le thème change la palette)
struct Skin {
    Color fill; ///< corps (une couleur clé du thème montre ce qu'elle montre : verre, dégradé)
    uint8_t fill_alpha; ///< 255 ; 0 : pas de corps (contour seul)
    Color border;
    uint8_t border_w; ///< 0, style::line_w ou style::border_w
    Color fg; ///< texte principal
    Color fg_soft; ///< 2e ligne, étiquette
    IconLook icon; ///< noire sur l'accent, atténuée si inactif
    bool notch = false; ///< encoche accent de 3 px à gauche (sélection, choix B)
    bool frame = false; ///< l'action principale ciblée : un filet de la couleur du texte, à ring du bord
};
Skin skin(Look look, State state, Ground ground);

/// Corps d'un composant : rayon selon la hauteur (style::radius_for), ou disque ; corps, encoche, contour
void body(Canvas &c, Rect16 r, const Skin &skin, bool disc = false);
/// Le corps d'un aspect posé sur le fond de la page ; rend sa peau, pour ce qui se peint dessus
Skin body(Canvas &c, Rect16 r, Look look, State state = {}, bool disc = false);
/// font_title si le texte tient dans width px, sinon font_body
style::FontRole fit(Canvas &c, Text t, uint16_t width);
/// Une ligne de texte dans r, qui finit par « ... » si elle ne tient pas (jamais coupée net)
/// (noipa : sinon GCC passe la couleur en trois mots, un par canal, à chacun des 130 appels)
[[gnu::noipa]] void label(Canvas &c, Rect16 r, Text t, style::FontRole font, Color fg, Align_t align = Align_t::LeftCenter());
[[gnu::noipa]] void label(Canvas &c, Rect16 r, Text t, Color fg); ///< en font_body, à gauche
/// Lignes que prend t en font_body dans width px (coupé comme paragraph)
uint8_t line_count(std::string_view t, uint16_t width);
/// Un paragraphe : le texte coupé aux espaces et aux '\n' (text::next_line) pour tenir dans la largeur de r, au plus
/// lines lignes et ce que r tient ; s'il reste du texte, la dernière ligne finit par « ... » (un mot plus long qu'une
/// ligne aussi). soft : la couleur des lignes après le premier '\n'. Rend les lignes peintes (comptées même hors de la
/// bande : la page s'en sert pour placer la suite)
uint8_t paragraph(Canvas &c, Rect16 r, Text t, style::FontRole font, Color fg, uint8_t lines = UINT8_MAX, Align_t align = Align_t::LeftCenter(),
    std::optional<Color> soft = std::nullopt);

// ---- Composants (§3.5) ----

/// Ce qui suit une ligne ou une valeur à droite. Un interrupteur n'est pas une cible : la ligne qui le porte l'est
enum class Accessory : uint8_t { none, chevron, toggle_off, toggle_on, toggle_mid, check };
/// Coins d'une ligne dans la carte de son groupe : la première a ceux du haut, la dernière ceux du bas
enum class Edge : uint8_t { middle = 0, first = 1, last = 2, single = 3 };

struct ButtonSpec {
    Text label {}; ///< une ligne ; trop long : l'icône puis 2 lignes, puis « ... »
    const img::Resource *icon = nullptr;
    const spool::Look *spool = nullptr; ///< une bobine (de spool_d) à la place de l'icône
    uint8_t spool_d = style::spool_s; ///< diamètre de la bobine (style::spool_xs à spool_m)
    std::optional<Tone> dot {}; ///< pastille d'état à droite, texte à gauche (tuiles de l'assistant)
    Look look = Look::raised;
    bool disc = false; ///< corps rond (couleurs de bobine, « − » et « + »)
    style::FontRole font = style::font_body; ///< font_value pour « − » et « + »
    Accessory accessory = Accessory::none; ///< un réglage oui/non : l'interrupteur à droite, le libellé à gauche (2 lignes au plus)
};
/// Hauteurs : style::h_chip, h_button_s, h_button, h_button_l, h_key
void button(Canvas &c, Rect16 body, const ButtonSpec &spec, State state);
/// Le plus courant, sans construire de ButtonSpec : un libellé, son aspect, une icône ou non
void button(Canvas &c, Rect16 body, Text label, Look look, State state, const img::Resource *icon = nullptr);
/// REGL-1 : la cible de rect zone_rect (style::with_ring du corps) est une action principale active, telle que button()
/// l'a peinte en dernier (Look::primary)
bool primary_at(Rect16 zone_rect);

struct TileSpec {
    const img::Resource *icon = nullptr;
    Color tile = style::tile; ///< une des teintes style::tile, tile_heat, tile_filament, tile_motion, tile_network
    Text title {}, subtitle {};
    Tone subtitle_tone = Tone::neutral;
    bool stacked = false; ///< icône au-dessus, libellé dessous, sans tuile d'icône ; sans libellé, l'icône au milieu
    Look look = Look::card;
    bool plain = false; ///< titre toujours en font_body : une grille où l'un des titres ne tient pas en gras (une police pour toutes)
};
/// Tuile d'icône de 24 px à pad du bord, titre à pad_s d'elle (gras s'il tient et si le corps fait h_tile ou plus, sauf
/// plain), sous-titre estompé ou de son ton. Pas de chevron : toute la tuile se touche
void tile(Canvas &c, Rect16 body, const TileSpec &spec, State state);
/// La place du texte d'une tuile (pas stacked) de corps r : après la tuile d'icône ; un long titre va jusqu'à pad_min du bord,
/// plutôt que coupé ou maigre
constexpr Rect16 tile_text(Rect16 r) {
    return layout::before(layout::after(r, layout::text_indent, 0), style::pad_min, 0);
}

struct ValueSpec {
    Text label {}; ///< étiquette, au-dessus, font_body, estompée
    Text value {}; ///< valeur, dessous, text_strong ou son ton
    Text sub {}; ///< ligne sous la valeur, texte doux
    const img::Resource *icon = nullptr; ///< avant l'étiquette
    std::optional<Color> mark {}; ///< carré de légende avant l'étiquette : la couleur d'une courbe du puits voisin
    Tone tone = Tone::neutral;
    bool big = false; ///< valeur en font_value (sinon font_title)
    bool plain = false; ///< valeur en font_body, même si elle tient en gras : la même police que sa voisine
    bool absent = false; ///< pas de valeur (« Non mesuré ») : estompée, mais lisible ; le gris des boutons éteints ne l'était pas
    Accessory accessory = Accessory::none;
    Look look = Look::card;
};
/// Une valeur précédée de son icône, dans une ligne d'icon_values
struct IconValue {
    const img::Resource *icon = nullptr;
    Text text {};
};
/// Une ligne de valeurs à icônes (« [buse] 215°  [plateau] 60°  [chambre] 35° ») : icône, gap_s, valeur ; pad_s entre deux
/// (un peu moins si la place manque) ; à gauche de line (Left…) ou centrée (Center…), haute de line_h(font_body)
void icon_values(Canvas &c, Rect16 line, std::span<const IconValue> items, Color fg, Align_t align = Align_t::LeftTop());

/// Carte de valeur : « étiquette au-dessus, valeur dessous », au milieu du corps (h_button loge les deux)
void value(Canvas &c, Rect16 body, const ValueSpec &spec, State state);
/// Le contenu seul, en haut d'area (un panneau), à pad_s, ou au milieu ; rend la hauteur prise depuis area.Top()
int16_t value_lines(Canvas &c, Rect16 area, const ValueSpec &spec, const Skin &skin, bool centred = false);

struct RowSpec {
    const img::Resource *icon = nullptr; ///< nullptr : pas de tuile, le libellé au bord (une ligne d'un choix)
    Color tile = style::tile;
    Text label {}; ///< « Titre » ou « Titre\nExplication »
    Text value {}; ///< à droite, estompée ou de son ton
    Accessory accessory = Accessory::none;
    Tone tone = Tone::neutral;
    uint16_t value_w = 0; ///< largeur laissée vide à droite pour une valeur dessinée par Prusa
    bool edited = false; ///< en cours de réglage à la molette : fond choice, 2e ligne « Molette : régler, clic : OK »
    bool selected = false; ///< choix courant (dialogue de choix) : aspect selected et coche à droite
    int16_t cut = 0; ///< coupée en bas d'une liste (ui::list) : la hauteur qui se voit ; son titre remonte, on le lit en entier
};
/// Ligne de liste, pas style::h_row : trait du haut (sauf la première), tuile d'icône à pad, libellé sur 1 ou 2 lignes,
/// valeur et accessoire calés à pad du bord droit. Une ligne coupée en bas d'une liste est simplement coupée par clip()
void row(Canvas &c, Rect16 row, const RowSpec &spec, State state, Edge edge);
/// Titre de section, gras à pad. Choix retenu (B, style::Choices) : sans filet, collé à la carte qu'il annonce (gap_s
/// au-dessus d'elle, la place libre au-dessus de lui), en text_soft ; variante A : au milieu, estompé, filet jusqu'au bord
void section(Canvas &c, Rect16 row, Text title);
/// Note : une icône du ton à la place de la tuile, la phrase en paragraphe de lines lignes (coupée aux espaces et aux
/// '\n'), en texte doux ou de son ton
void note(Canvas &c, Rect16 row, Text text, Tone tone = Tone::neutral, uint8_t lines = 2);
/// Note d'avancement (écran de mesure) : anneau (percent < 0 : il tourne, position spin), la phrase en paragraphe de
/// lines - 1 lignes, et dessous une barre si percent >= 0. Hauteur : layout::note(lines)
void progress_note(Canvas &c, Rect16 row, Text text, int8_t percent, uint8_t spin, uint8_t lines = 2);
/// Curseur de défilement dans track (4 px de large) : shown éléments visibles sur count, à partir de offset
void scrollbar(Canvas &c, Rect16 track, int shown, int count, int offset);

/// Une place d'une liste (gabarit « liste ») : une ligne, un titre de section ou une note, telle que l'écran la décrit
/// au moment du dessin
struct ListItem {
    enum class Kind : uint8_t { none, row, section, note };
    Kind kind = Kind::none;
    RowSpec row {}; ///< une ligne ; section et note : row.label est le texte, row.tone le ton de la note
    State state {};
    Edge edge = Edge::single; ///< une carte par groupe de lignes, entre deux titres de section
};
/// Une liste décrite place par place au dessin : rien n'est gardé, une liste de 40 lignes ne coûte qu'une place sur la
/// pile (item() la remplit). Liste G : menu_od3d.cpp ; banc : pages_reglages.cpp
struct ListSpec {
    Rect16 rect = layout::list; ///< zone de la liste (layout::list, layout::list_tall)
    int16_t pitch = style::h_row; ///< layout::row_pitch
    uint8_t places = 0; ///< places peintes depuis le haut, la ligne coupée en bas comprise
    int count = 0, first = 0, shown = 0; ///< curseur : lignes de la liste, première montrée, lignes entières montrées
    void (*item)(const void *ctx, uint8_t place, ListItem &out) = nullptr;
    const void *ctx = nullptr;
};
/// Les places dans rect (la dernière coupée net en bas), au pas pitch, puis le curseur de défilement si count > shown.
/// Le fond de la page est déjà peint (c.background). Une note : son icône et une ou deux lignes au milieu de sa place
void list(Canvas &c, const ListSpec &spec);

struct PanelSpec {
    Text title {}; ///< font_body, estompé, à (pad, pad_s) : panel_head
    Text note {}; ///< à droite du titre, calée à droite
    Tone note_tone = Tone::neutral;
    Look look = Look::card; ///< card ou well
};
/// Panneau ou puits : corps, titre, note calée à droite (le titre s'arrête avant elle, « ... » s'il la touche) ; rend
/// l'intérieur (panel_inner). Aucun pointillé dans un puits : un seuil est un trait plein de 1 px avec sa légende
Rect16 panel(Canvas &c, Rect16 rect, const PanelSpec &spec);
/// La ligne du titre d'un panneau (pour y caler des légendes à droite) : son encre à pad_s du haut
constexpr Rect16 panel_head(Rect16 rect) {
    return Rect16(rect.Left() + style::pad, rect.Top() + style::pad_s - style::ink_top(style::font_body), rect.Width() - 2 * style::pad, style::line_h(style::font_body));
}
/// L'intérieur d'un panneau (ce que panel() rend) : sous la ligne du titre (head : un titre ou une note), à pad des bords
constexpr Rect16 panel_inner(Rect16 rect, bool head = true) {
    const Rect16 in = layout::inset(rect, style::pad);
    return head ? Rect16::fromLTRB(in.Left(), panel_head(rect).Top() + panel_head(rect).Height() + style::gap_s, in.Left() + in.Width(), in.Top() + in.Height()) : in;
}

struct Legend {
    Color mark; ///< la couleur de la courbe
    Text text {};
};
/// Légendes d'un puits, calées à droite dans la ligne r : « ■ X  ■ Y »
void legend(Canvas &c, Rect16 r, std::span<const Legend> items);

struct StepSpec {
    enum class Mark : uint8_t { todo, current, done, failed, skipped };
    Text text {};
    Mark mark = Mark::todo;
};
/// Liste d'étapes : repère de 16 px + texte, pas de style::line_h(font_body) + 3 (19 px)
void steps(Canvas &c, Rect16 rect, std::span<const StepSpec> steps);
/// Bandeau horizontal de puces, une par étape, en colonnes égales (hauteur h_chip) ; une étape sautée est éteinte
void step_band(Canvas &c, Rect16 rect, std::span<const StepSpec> steps);
/// Barre d'avancement : piste line, remplissage du ton, bouts en pastille, haute de style::h_bar
void bar(Canvas &c, Rect16 rect, uint8_t percent, Tone tone = Tone::accent);
/// Largeur d'un accessoire (interrupteur 36, chevron 10, coche 16 ; 0 sans)
constexpr int16_t accessory_w(Accessory a) {
    return a == Accessory::none ? 0 : a == Accessory::chevron ? 10
        : a == Accessory::check                                ? style::icon
                                                               : style::toggle_w;
}
/// « 45 % » calé à droite de la ligne r (haute d'une ligne de font_body) ; rend sa largeur
int16_t percent(Canvas &c, Rect16 r, int value);
/// Accessoire, son bord gauche en at.x, centré sur at.y
void accessory(Canvas &c, point_i16_t at, Accessory a, State state);
/// Pastille d'état de style::dot px, son coin haut gauche en at
void dot(Canvas &c, point_i16_t at, Tone tone);
/// Anneau de 16 px au milieu de box : un quart en accent qui tourne (percent < 0, step de spinner::step_at(ticks)), ou
/// l'arc de l'avancement
void spinner(Canvas &c, Rect16 box, uint8_t step, int8_t percent = -1);
/// Une icône teintée d'un ton (avertissement jaune, échec rouge, coche verte)
void tone_icon(Canvas &c, point_i16_t at, Tone tone);
/// « Bientôt vide » : le triangle dans le coin d'une carte de bobine. À côté de la bobine ou de son poids, il les poussait hors
/// du milieu (retour du 26/12)
void low_mark(Canvas &c, Rect16 card);

/// L'image du modèle pendant l'impression : sous la hauteur atteinte (ligne cut de l'écran) telle quelle, au-dessus en
/// gris sombre (la moitié de la luminance), sur cut un trait de l'accent de 1 px sur toute la largeur ; au-dessus, un
/// point de fond (image == under) ne change pas. La règle de PrintThumb (écran Impression), pour le banc et pour une
/// image calculée par la page (print_image, par Canvas::pixels)
Color print_point(Color image, Color under, int y, int16_t cut);
void print_image(Canvas &c, Rect16 r, Canvas::PixelFn image, const void *ctx, int16_t cut);

// ---- Feuille (§3.6) ----

/// La hauteur de la feuille, en px. small : {0, 154, 480, 166} (question, échec ; couvre tout le bandeau d'état de l'écran
/// Impression, à 156 px) ; large : {0, 114, 480, 206} (éditeur de valeur, fiche de bobine) ; sheet_fit() : celle d'un texte court
enum class SheetSize : uint8_t { small = 166, large = 206 };
constexpr Rect16 sheet_rect(SheetSize s) {
    return layout::bottom(style::screen_rect, uint8_t(s));
}
/// La feuille d'un texte haut de text_h px : pas de vide entre lui et les boutons. Sous le bandeau d'état de l'écran Impression
/// (y 184), small, ou large : jamais un bandeau coupé en deux
constexpr SheetSize sheet_fit(int text_h) {
    const int h = text_h + 3 * style::pad + style::h_button;
    return h <= style::screen_h - 184 ? SheetSize(h) : h <= int(SheetSize::small) + style::gap_s ? SheetSize::small : SheetSize::large;
}
/// Moins pad_l à gauche et à droite, pad en haut et en bas
constexpr Rect16 sheet_inner(SheetSize s) {
    const Rect16 r = sheet_rect(s);
    return Rect16::fromLTRB(r.Left() + style::pad_l, r.Top() + style::pad, r.Left() + r.Width() - style::pad_l, r.Top() + r.Height() - style::pad);
}
/// 1re ligne (font_title), à droite d'un repère de 16 px
constexpr Rect16 sheet_title(SheetSize s) {
    return layout::after(layout::top(sheet_inner(s), style::line_h(style::font_title)), style::icon);
}
/// Rangée du bas : bouton i de n (1 à 3), hauts de h_button
constexpr Rect16 sheet_button(SheetSize s, uint8_t i, uint8_t n) {
    return layout::column(layout::bottom(sheet_inner(s), style::h_button), n, i);
}
/// Entre le titre et les boutons, aligné sur le titre
constexpr Rect16 sheet_text(SheetSize s) {
    const Rect16 t = sheet_title(s);
    return Rect16::fromLTRB(t.Left(), t.Top() + t.Height() + style::gap, t.Left() + t.Width(), sheet_button(s, 0, 1).Top() - style::gap);
}

/// Ce que la page dessine sous une feuille ouverte : jusqu'au bas des coins arrondis de la feuille (le reste est caché)
constexpr Rect16 sheet_above(SheetSize s) {
    return layout::top(style::screen_rect, sheet_rect(s).Top() + style::radius);
}

struct SheetSpec {
    Tone tone = Tone::neutral; ///< le repère du titre : warning (question), danger (échec), ok ; neutral : pas de repère, titre au bord
    Text title {};
    Text text {}; ///< lignes séparées par '\n' : la 1re en texte, les suivantes en texte doux
    bool busy = false; ///< une opération en cours : l'anneau à la place du repère
    uint8_t spin = 0; ///< position de l'anneau (spinner::step_at)
    int8_t percent = -1; ///< 0 à 100 ; -1 : inconnu, l'anneau tourne
    bool handle = true; ///< la poignée : la feuille se ferme sans répondre
};
/// Le repère de la feuille : l'icône du ton, ou l'anneau
constexpr Rect16 sheet_mark(SheetSize s) {
    const Rect16 t = sheet_title(s);
    return Rect16(sheet_inner(s).Left(), int16_t(t.Top() + (t.Height() - style::icon) / 2), style::icon, style::icon);
}
/// Corps de la feuille (fond surface, coins du haut arrondis, poignée), repère (s'il y a un titre), titre et texte. À appeler après la
/// fonction de la page dessous, qui peint alors par c.within(sheet_above(s)) : ses coins laissent voir la vraie page.
/// Les boutons ensuite, par ui::button dans sheet_button() (raised, primary ou outline)
void sheet(Canvas &c, SheetSize s, const SheetSpec &spec);

// ---- Bandeau d'état (§3.7), rempli depuis od3d::op_status ----

struct Status {
    enum class Kind : uint8_t {
        none, ///< rien : bandeau caché (en-tête) ou vide (impression)
        info, ///< une information, aucune action en cours (écran Impression seulement)
        busy, ///< une action en cours
        ask, ///< l'action attend une réponse
        failed, ///< une action a échoué
    };
    Kind kind = Kind::none;
    int8_t percent = -1; ///< 0 à 100 ; -1 : inconnu, l'anneau tourne
    bool opens = true; ///< busy, ask, failed : le toucher ouvre sa feuille, chevron à droite
    uint8_t spin = 0; ///< position de l'anneau (spinner::step_at)
    uint8_t serial = 0; ///< change quand text change (son tampon est réécrit en place) : la comparaison passe par lui
    /// « Chargement 2 · Purge » : avant « · » en fort, après en doux ; coupé aux espaces au dessin, « ... » à la fin
    /// (UI-03). Un tampon qui vit plus longtemps que le Status (celui d'op_status, 128 o, ou de l'écran) : pas de copie
    const char *text = "";
    bool operator==(const Status &) const = default;
};
/// Corps de h_chrome en pastille, une seule cible (tag_status). 19/12 : plus d'« Annuler » dedans, petit et inaccessible à la
/// molette quand l'étape changeait ; il est dans la feuille de l'opération (status_sheet_od3d.hpp)
void status_band(Canvas &c, Rect16 body, const Status &status, State state);

// ---- En-tête et barre d'onglets (§3.8) : géométrie de od3d::Header et od3d::TabBar, au point près ----

inline constexpr uint8_t no_tab = 0xff;

/// Ce que montrent l'en-tête et les onglets ; tout modèle de page commence par lui
struct Chrome {
    Text title {};
    bool has_back = false;
    bool compact = false; ///< en-tête de 31 px des écrans de Prusa (sans retour)
    bool covered = false; ///< sous une alerte ou le clavier de Prusa : la flèche et les températures ne répondent pas, elles s'éteignent
    int16_t nozzle = 0, bed = 0, chamber = -1; ///< °C ; négatif : « --° »
    const img::Resource *network = nullptr; ///< icône du réseau (lan, wifi…) ; nullptr : pas d'icône
    bool network_up = true; ///< false : icône atténuée
    std::array<char, 9> clock {}; ///< « 19:43 » ou « 07:43 PM »
    island::Face island {}; ///< pastille : impression, processus, préchauffage ; Kind::none : cachée
    std::array<char, 16> island_text {}; ///< son texte, écrit par l'écran (island::text, qui traduit)
    uint8_t spin = 0; ///< position de l'anneau de la pastille quand il tourne (spinner::step_at)
    Status status {}; ///< bandeau d'état : busy, ask ou failed le montrent à la place du titre et des températures
    std::array<char, 48> notice {}; ///< alerte de 8 s à la place du titre, 2 lignes séparées par '\n' ; vide : rien
    uint8_t tab = 0; ///< onglet actif 0 à 3 ; no_tab : pas de barre d'onglets
    uint8_t focus = no_focus; ///< tag de la cible qui a le focus
    bool operator==(const Chrome &) const = default;
};
extern const Chrome no_chrome; ///< Chrome {} : le départ d'un modèle, copié d'un bloc et non champ par champ dans le constructeur de chaque écran
/// Retour, titre ou alerte, pastille, températures, réseau, heure, trait ; ou le bandeau d'état
void header(Canvas &c, const Chrome &chrome);
/// Trait, 4 onglets (icône teintée, libellé), repère de l'onglet actif
void tab_bar(Canvas &c, const Chrome &chrome);
/// Les cibles de l'en-tête et des onglets (une page numérote les siennes à partir de 0)
inline constexpr uint8_t tag_back = 0xf0, tag_temps = 0xf1, tag_island = 0xf2, tag_status = 0xf3, tag_tab = 0xf8; ///< tag_tab + 0 à 3

/// Corps des éléments de l'en-tête (pour poser les cibles ui::Zone) ; clock_chars : 5 (24 h) ou 8 (12 h)
struct HeaderParts {
    Rect16 back, title, island, temps, status;
    point_i16_t network;
    Rect16 clock, line;
};
HeaderParts header_parts(bool has_back, bool compact, uint8_t clock_chars);
/// Corps de l'onglet i (toute la case, sous le trait)
constexpr Rect16 tab_rect(uint8_t i) {
    return Rect16(style::tab_w * i, style::tab_bar_rect.Top(), style::tab_w, style::tab_bar_rect.Height());
}

} // namespace od3d::ui
