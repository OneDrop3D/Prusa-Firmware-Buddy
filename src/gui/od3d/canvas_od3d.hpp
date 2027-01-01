/// @file
/// OneDrop3D (refonte de l'interface, PLAN_2026-12-10_interface.md §3.1, §3.2) : le moteur par bandes.
///
/// Une page est une fonction pure `paint(Canvas &, const Modèle *)`. render() la rappelle pour chaque bande de quelques
/// lignes : la bande est composée en mémoire du fond vers le dessus (fond du thème, cartes, coins, textes, icônes, tous
/// mélangés aux vrais points déjà dans la bande), puis envoyée. Toute la page part dans une seule fenêtre de l'écran,
/// d'un seul flux, au lieu de ~330 petites fenêtres.
///
/// Règles :
/// - Tout se mélange à ce qui est déjà dans la bande : l'ordre des appels est l'ordre des couches.
/// - Une fonction de page ne lit que son modèle, ne garde rien d'un appel au suivant, ne lit ni fichier ni réglage,
///   n'appelle ni `_()` ni `snprintf` : elle est appelée jusqu'à 160 fois par page (une fois par bande).
/// - Mêmes points quelle que soit la hauteur des bandes, qu'on dessine la page entière ou un rectangle, avec ou sans
///   place au tas (le banc d'images, tests/unit/feature/od3d/banc, le vérifie pour chaque page).
/// - Code pur : ni display.hpp, ni ili9488.hpp, ni Marlin, ni window.hpp. Compilé et testé sur l'hôte.
///
/// Une fonction de page commence par `c.background(…)` : la bande arrive avec les restes de la précédente.
/// Un composant (ui_od3d.hpp) commence par `if (!c.touches(r)) return;` : écarté, il ne coûte qu'un test.
#pragma once

#include "style_od3d.hpp"
#include "text_od3d.hpp"

#include <align.hpp>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <guitypes.hpp>
#include <optional>
#include <Rect16.h>
#include <span>
#include <string_view_utf8.hpp>
#include <utility>
#include <utils/color.hpp>

namespace od3d::spool {
struct Look;
}

namespace od3d::ui {

/// Les fonds d'une page
enum class Ground : uint8_t {
    page, ///< le dégradé du thème (style::screen)
    illustration, ///< l'illustration du thème (accueil) ; unie en Classique
};

/// Aspect d'une icône
enum class IconLook : uint8_t {
    plain, ///< telle quelle
    black, ///< les gris passent au noir (sur l'accent), comme ropfn::swap_bw
    dimmed, ///< atténuée (inactif), comme ropfn::shadow
};

/// Un texte à dessiner, résolu au dernier moment et une seule fois par dessin (Frame::chars). Deux mots, passés en registres :
/// chaque bouton, chaque ligne et chaque modèle en portent
class Text {
public:
    enum class Kind : uint8_t { none, msgid, ram, view };
    constexpr Text() = default;
    constexpr Text(Kind kind, const char *chars) ///< msgid anglais à traduire, ou texte déjà en RAM terminé par '\0'
        : tag(kind == Kind::msgid ? tag_msgid : tag_ram)
        , at(chars) {}
    /// Libellé d'un élément de menu de Prusa ; MakeNULLSTR() : aucun texte
    explicit Text(const string_view_utf8 &view)
        : Text(std::bit_cast<Text>(view)) {}

    constexpr Kind kind() const { return tag == tag_msgid ? Kind::msgid : tag == tag_ram ? Kind::ram
            : empty()                                                                    ? Kind::none
                                                                                         : Kind::view; }
    const char *chars() const { return static_cast<const char *>(at); } ///< d'un msgid ou d'un texte en RAM
    string_view_utf8 view() const { return std::bit_cast<string_view_utf8>(*this); }
    constexpr bool empty() const { return !tag && !at; }
    /// Le même texte : même msgid ou même tampon (l'adresse), même libellé de Prusa (is_same_ref)
    bool operator==(const Text &) const = default;

private:
    // Les deux mots d'un string_view_utf8, où tag n'a jamais ces deux valeurs (0, impair, ou l'adresse d'un FILE)
    static constexpr uintptr_t tag_msgid = 2, tag_ram = 4;
    uintptr_t tag = 0;
    const void *at = nullptr;
};
static_assert(sizeof(Text) == sizeof(string_view_utf8));

/// ui::tr(N_("Files")) : traduit au premier emploi du dessin
constexpr Text tr(const char *msgid) {
    return { Text::Kind::msgid, msgid };
}

/// Un tampon du modèle (« 47 % », un nom de fichier), terminé par '\0'
constexpr Text raw(const char *ram) {
    return { Text::Kind::ram, ram };
}

/// Le libellé d'un élément de Prusa (la clé du cache est string_view_utf8::is_same_ref)
inline Text of(const string_view_utf8 &view) {
    return Text(view);
}

/// Ce qu'un dessin garde en mémoire : un bloc pris au tas à sa création (en gardant la réserve du tas), rendu à sa
/// destruction. Il copie chaque texte une fois et décode chaque icône une fois ; il garde aussi le décodeur des icônes
/// (520 o hors de la pile de l'interface). Plein, ou sans place : le texte ou l'icône est relu à chaque bande (plus lent,
/// mêmes points). render() en crée un pour toute la page.
class Frame {
public:
    explicit Frame(size_t wanted = 8192); ///< wanted, puis ses trois quarts, 3/8, 3/16, puis rien ; 0 : chemins lents
    ~Frame();
    Frame(const Frame &) = delete;
    Frame &operator=(const Frame &) = delete;

    /// Les octets UTF-8 du texte (sans '\0'), copiés une fois par dessin dans le bloc, sans limite de longueur. Le bloc
    /// plein ou absent : copiés dans un tampon de scratch_size octets (le texte coupé à scratch_size - 1 octets, à la
    /// fin d'un caractère), valables jusqu'au prochain appel de chars()
    std::span<const char> chars(Text t);

    /// Une icône décodée une fois par dessin, en RGBA 4444 (2 octets par point : r << 4 | g, b << 4 | a) ; une icône
    /// d'une seule couleur (tint, rgb 4 bits) ne garde que sa couverture, 4 bits par point. px nul : pas gardée
    struct Icon {
        const uint8_t *px = nullptr;
        uint16_t w = 0, h = 0;
        bool colour = false;
        uint16_t tint = 0;
    };
    Icon icon(const img::Resource &res);

    /// Octets du bloc (0 : pas de place au tas)
    size_t size() const { return size_; }

    /// Repérage (render) : au plus un texte ou une icône lu par passage ; take_loaded() dit s'il y en a eu un, et l'oublie
    bool loaded() const { return loaded_; }
    bool take_loaded() { return std::exchange(loaded_, false); }
    /// La bande a peint des lettres ou une icône, les plus longues à calculer
    void note_heavy() { heavy_ = true; }
    bool take_heavy() { return std::exchange(heavy_, false); }

    static constexpr size_t scratch_size = 160;

    uint8_t memo = 0; ///< à la page : une mesure faite une fois par dessin, pas à chaque bande (0 : pas encore faite)

    struct Work; ///< le décodeur des icônes et son tampon de lecture
    Work *work() const { return work_; } ///< nullptr : pas de place au bloc, le décodeur est sur la pile (chemin lent)

private:
    struct Entry;
    Entry *find(const void *key, const string_view_utf8 *view);
    Entry *add(const void *key, const string_view_utf8 *view, size_t bytes);

    uint8_t *block_ = nullptr;
    Work *work_ = nullptr;
    size_t size_ = 0;
    size_t used_ = 0;
    uint8_t entries_ = 0;
    bool loaded_ = false; ///< add() a rangé quelque chose
    bool heavy_ = false;
    std::array<char, scratch_size> scratch_;
};

/// Une bande en cours de composition. Tout est en coordonnées de l'écran ; tout est coupé à clip().
class Canvas {
public:
    /// px : les points de band, 3 octets par point (bleu, vert, rouge), ligne après ligne ; clip : la partie de la bande
    /// à repeindre (coupée à band). px nul : un repérage, rien n'est peint, le Frame lit d'avance ce que band demandera
    Canvas(Rect16 band, uint8_t *px, Rect16 clip, Frame &frame);

    Rect16 clip() const { return clip_; }
    /// r coupe clip() : sinon un composant sort tout de suite, sans rien calculer
    bool touches(Rect16 r) const {
        // Des milliers de fois par page : Rect16::Right(), Bottom() et IsEmpty() y seraient cinq appels de fonction (-Os)
        const auto meet = [](int16_t a, uint16_t a_size, int16_t b, uint16_t b_size) { return a <= int16_t(b + b_size - 1) && b <= int16_t(a + a_size - 1); };
        return (px_ || !frame_.loaded()) && r.Width() && r.Height() && meet(r.Left(), r.Width(), clip_.Left(), clip_.Width())
            && meet(r.Top(), r.Height(), clip_.Top(), clip_.Height());
    }
    Ground ground() const { return ground_; } ///< le fond posé par background()
    Frame &frame() { return frame_; }

    /// Tout clip() : le dégradé de la page (Ground::page) ou l'illustration (Ground::illustration)
    void background(Ground ground);
    /// Aplat ; alpha < 255 : mélangé au dessous (point + (c - point) × alpha / 256, comme le verre du thème : 150)
    void fill(Rect16 r, Color c, uint8_t alpha);
    void fill(Rect16 r, Color c); ///< sans rien dessous
    /// Rectangle arrondi (rayon coupé à la moitié du plus petit côté), bords lissés sur le dessous ; corners : MIC_…
    void round(Rect16 r, uint8_t radius, Color c, uint8_t alpha, uint8_t corners = MIC_ALL_CORNERS);
    void round(Rect16 r, uint8_t radius, Color c); ///< sans rien dessous, ses quatre coins
    /// Contour arrondi de width px vers l'intérieur de r, lissé des deux côtés
    void border(Rect16 r, uint8_t radius, Color c, uint8_t width);
    /// Une ligne (jusqu'au premier '\n'), coupée à r au caractère près, posée selon align ; lettres mélangées au dessous
    void text(Rect16 r, Text t, style::FontRole font, Color fg, Align_t align = Align_t::LeftCenter());
    /// La même avec des octets UTF-8 (une partie d'un texte : la 2e ligne de chars())
    /// (noipa, comme ui::label : la couleur dans un mot, pas dans trois)
    [[gnu::noipa]] void text(Rect16 r, std::span<const char> utf8, style::FontRole font, Color fg, Align_t align = Align_t::LeftCenter());
    /// Icône de qoi.data, son coin haut gauche en at, mélangée par son alpha ; l'orange de Prusa y devient l'accent du thème
    void icon(point_i16_t at, const img::Resource &icon, IconLook look = IconLook::plain);
    /// La même, teintée : chaque point prend tint × sa luminance (une icône blanche devient tint), mélangé par son alpha.
    /// Onglet actif ou estompé, avertissement jaune, échec rouge, coche verte
    void icon(point_i16_t at, const img::Resource &icon, Color tint);
    /// Le même Canvas, coupé en plus à r : ce qui est peint par lui reste dans r (encoche, remplissage d'une barre)
    Canvas within(Rect16 r) const;
    /// La même bande, où ce qui se peint à sa place arrive dy lignes plus bas : une feuille tirée au doigt
    Canvas lowered(int16_t dy) const;
    /// Bobine de diamètre d (spool_draw.hpp) ; ring : anneau de 2 px autour (l'image déborde alors de 2 px)
    void spool(point_i16_t at, const spool::Look &look, uint8_t d, std::optional<Color> ring = std::nullopt);
    /// Anneau d'attente ou d'avancement dans le carré centré de box : track partout, arc de from_deg (0 : en haut) sur
    /// sweep_deg dans le sens des aiguilles d'une montre
    void ring(Rect16 box, uint8_t width, Color track, Color arc, uint16_t from_deg, uint16_t sweep_deg);
    /// Trait de a à b (centres des points), large de width px, bouts arrondis, bords lissés sur le dessous : chevrons,
    /// courbes (une suite de traits qui se touchent). Calculé sur la boîte du trait seulement
    [[gnu::noipa]] void line(point_i16_t a, point_i16_t b, uint8_t width, Color c);
    /// Dessin calculé point par point (bloc « dessin propre » d'une page) : under est le point déjà dans la bande
    using PixelFn = Color (*)(const void *ctx, int x, int y, Color under);
    void pixels(Rect16 r, PixelFn fn, const void *ctx);
    /// Une image, rangée par rangée : fn écrit les points [x0, x1] de la rangée y dans out, qui a déjà ceux du dessous (bleu, vert,
    /// rouge). Pour une grande image : pixels() fait un appel de fonction par point
    using RowFn = void (*)(const void *ctx, uint8_t *out, int x0, int x1, int y);
    void rows(Rect16 r, RowFn fn, const void *ctx);

private:
    uint8_t *at(int x, int y) const { return px_ + 3 * ((y - band_.Top()) * band_.Width() + (x - band_.Left())); }
    /// Les points de l'icône (r, g, b, a sur 4 bits) qui coupent le clip : dot(x, y, point)
    template <class Dot>
    void each_icon_point(Rect16 box, const img::Resource &res, Dot &&dot);

    Rect16 band_;
    uint8_t *px_;
    Rect16 clip_;
    Frame &frame_;
    Ground ground_ = Ground::page;
};

/// La fonction de dessin d'une page, ou d'une zone
using Paint = void (*)(Canvas &c, const void *model);
/// La sortie : même signature que ili9488_draw_bands. fill ne touche pas à l'écran.
using BandFill = void (*)(const void *ctx, uint8_t *out, Rect16 band);
using Sink = void (*)(Rect16 rect, BandFill fill, const void *ctx);

/// Recompose rect (coupé à l'écran) depuis le fond et l'envoie d'un seul flux : paint est appelée une fois par bande,
/// avec un Frame pour tout le dessin. Ne rend pas la fenêtre de l'illustration (theme::release(), comme Screens::Draw).
/// Rend les octets du Frame (0 : pas de place au tas, chemins lents ; la page d'essai le dit, screen_demo_od3d.hpp)
size_t render(Rect16 rect, Paint paint, const void *model, Sink sink);

/// Peint le trou i (Holes::rects[i]) à son tour
using HoleFn = void (*)(void *ctx, size_t i);
/// Les trous d'un rendu : les rectangles des fenêtres directes prêtes (une image gardée qui les couvre en entier)
struct Holes {
    std::span<const Rect16> rects;
    HoleFn paint = nullptr;
    void *ctx = nullptr;
};
/// Au-delà, un trou est recomposé comme le reste ; à 4, les autres se peignaient après le flux et les onglets (T135)
inline constexpr size_t max_holes = 12;
/// Comme render, sauf sous les trous : rien n'y est envoyé (ni aplat, ni icône d'attente). Le reste part de haut en bas,
/// un flux par morceau (bandes coupées aux bords des trous, morceaux de gauche à droite) ; holes.paint(ctx, i) peint le
/// trou i juste après les morceaux au-dessus de lui et à sa gauche. Un seul Frame pour tous les morceaux. Sans trou,
/// appeler l'autre render (son cadre de pile est plus petit). Pas en ligne : son cadre ne s'ajoute pas à celui de
/// l'appelant quand il n'y a pas de trou
[[gnu::noinline]] size_t render(Rect16 rect, Paint paint, const void *model, Sink sink, const Holes &holes);

/// La place d'une ligne de width points dans r, selon align ; au milieu : son encre, pas sa boîte (style::middle)
inline Rect16 line_box(Rect16 r, int width, style::FontRole font, Align_t align) {
    Rect16 box(0, 0, uint16_t(width), style::line_h(font));
    box.Align(r, align);
    return align.Vertical() == Align_t::vertical::center ? Rect16(box.Left(), style::middle(r, font), box.Width(), box.Height()) : box;
}

/// Le vide avant la première lettre de s et après la dernière, dans leurs chasses : un texte posé au milieu l'est par son encre
/// (Canvas::text). Un chiffre à la fin compte toujours pour 1 point, seul excepté : un nombre qui change ne tremble pas
struct Blank {
    int before = 0, after = 0;
    /// Où commence une ligne de width points pour que son encre soit au milieu de r
    int left_in(Rect16 r, int width) const { return r.Left() + (r.Width() - width + before + after) / 2 - before; }
};
Blank blank(std::string_view s, style::FontRole font);

/// Largeur en points de la première ligne de utf8 (text::width)
inline int16_t width(std::span<const char> utf8, style::FontRole font = style::font_body) {
    return int16_t(text::width({ utf8.data(), utf8.size() }, font));
}

// ---- Liaisons : définies pour le firmware dans canvas_fw_od3d.cpp, pour l'hôte par le banc d'images ----

/// Lit out.size() octets à offset dans qoi.data (/system/res/qoi.data sur l'imprimante) ; rend les octets lus
size_t read_resource(uint32_t offset, std::span<std::byte> out);
/// La traduction d'un msgid (`_()` sur l'imprimante ; l'anglais dans le banc)
string_view_utf8 translate(const char *msgid);
/// Un bloc du tas pour un Frame, rendu par free() ; nullptr s'il entamerait la réserve du tas (TLS de Prusa Connect)
void *frame_alloc(size_t bytes);

#ifdef UNITTESTS
/// Banc : chaque texte avant son dessin (box : sa ligne entière) ; false : ne pas le dessiner (fond sous les textes)
inline bool (*test_text)(Rect16 box, Color fg, style::FontRole font, std::span<const char> utf8) = nullptr;
/// Banc (marges_test.cpp) : ce qu'une page pose, dans l'ordre : une surface (aplat, corps, contour), un texte, une icône ou
/// une bobine (anneau compris) dans rect, coupé à clip
struct Drawn {
    enum class Kind : uint8_t { surface, text, icon, spool };
    Kind kind;
    Rect16 rect, clip;
    std::span<const char> text {};
    style::FontRole font = style::font_body;
    const img::Resource *icon = nullptr;
    std::optional<Rect16> middle {}; ///< un texte posé au milieu : le rectangle dont il doit tenir le milieu
};
inline void (*test_drawn)(const Drawn &) = nullptr;
/// Banc : points écrits dans les bandes (coût d'une page)
inline uint32_t test_written = 0;
/// Banc : un tampon du modèle (ui::raw) lu à la place d'un autre (textes trop longs) ; nullptr : tel quel
inline std::span<const char> (*test_ram)(const char *chars) = nullptr;
#endif

} // namespace od3d::ui
