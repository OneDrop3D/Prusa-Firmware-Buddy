/// @file
/// OneDrop3D : le moteur par bandes (canvas_od3d.hpp, PLAN_2026-12-10_interface.md §3.1, §3.2). Code pur : il n'inclut
/// ni display.hpp, ni ili9488.hpp, ni Marlin, ni window.hpp ; les polices, les icônes, les traductions et le tas
/// passent par les liaisons (canvas_fw_od3d.cpp sur l'imprimante, le banc d'images sur l'hôte).
///
/// Pas de flottant par point dans fill, round, border et text : entiers seulement (150 000 points par page). Chaque
/// point se calcule depuis ses coordonnées à l'écran et le point déjà dans la bande : rien ne dépend de la hauteur de
/// la bande ni de l'ordre des dessins.
#include "canvas_od3d.hpp"

#include "motion_od3d.hpp"
#include "spool_draw.hpp"
#include "theme_od3d.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <gui/qoi_decoder.hpp>
#include <new>
#include <numbers>

namespace od3d::font {

/// Le dessin d'une lettre : sa boîte dans la ligne (haute de style::line_h) et ses points, 4 bits chacun, dès bits[at]
struct Box {
    uint16_t at;
    uint8_t left, top, w, h;
};

namespace {
#include "font_table_od3d.inc"
}

/// style::ink_top et ink_bottom disent vrai pour cette lettre
constexpr bool inked(const Box *boxes, style::FontRole role, char letter) {
    const Box &b = boxes[index(widths(role), letter)];
    return b.top == style::ink_top(role) && b.top + b.h == style::ink_bottom(role);
}
static_assert(inked(body_box, style::font_body, 'H') && inked(title_box, style::font_title, 'H') && inked(value_box, style::font_value, 'H') && inked(hero_box, style::font_hero, '0'));

} // namespace od3d::font

// Banc : ce que la page pose (ui::test_drawn) ; rien dans le firmware
#ifdef UNITTESTS
    #define DRAWN(...) test_drawn ? test_drawn({ __VA_ARGS__ }) : void()
#else
    #define DRAWN(...) void()
#endif

namespace od3d::ui {

struct Frame::Work {
    qoi::Decoder decoder;
    std::array<std::byte, 256> chunk;
};

namespace {

    void wrote([[maybe_unused]] int n) {
#ifdef UNITTESTS
        test_written += uint32_t(n);
#endif
    }

    void put(uint8_t *p, Color c) {
        p[0] = c.b;
        p[1] = c.g;
        p[2] = c.r;
    }

    Color get(const uint8_t *p) {
        return Color::from_rgb(p[2], p[1], p[0]);
    }

    /// Le point devient point + (c - point) × a / 256, comme le verre du thème (mix256 de theme_od3d.cpp) ; 255 : c
    void mix(uint8_t *p, Color c, uint8_t a) {
        if (a == 255) {
            put(p, c);
        } else if (a) {
            p[0] = uint8_t(p[0] + ((int(c.b) - p[0]) * a >> 8));
            p[1] = uint8_t(p[1] + ((int(c.g) - p[1]) * a >> 8));
            p[2] = uint8_t(p[2] + ((int(c.r) - p[2]) * a >> 8));
        }
    }

    /// Bords d'un rectangle, compris : à prendre une fois avant une boucle. Rect16::Right() et Bottom() sont trois appels de
    /// fonction ; relus à chaque point, ils prenaient la moitié du temps d'un dessin (audit du 25/12)
    struct Edges {
        int left, top, right, bottom;
        explicit Edges(const Rect16 &r)
            : left(r.Left())
            , top(r.Top())
            , right(r.Right())
            , bottom(r.Bottom()) {}
    };

    struct Drawings {
        const font::Box *box;
        const uint8_t *bits;
    };
    Drawings drawings(style::FontRole role) {
        switch (role) {
        case style::FontRole::title:
            return { font::title_box, font::title_bits };
        case style::FontRole::value:
            return { font::value_box, font::value_bits };
        case style::FontRole::hero:
            return { font::hero_box, font::hero_bits };
        default:
            return { font::body_box, font::body_bits };
        }
    }

    /// alpha réduit à la couverture k (0 à 16)
    uint8_t scaled(uint8_t alpha, int k) {
        return k >= 16 ? alpha : uint8_t(alpha * k >> 4);
    }

    // ---- Coins : couverture sur 16 niveaux ----
    // Comme spool::corner_beyond_quarters (display::draw_rounded_rect), en seizièmes : la part d'une fenêtre de 1 px
    // posée le long du rayon qui tombe dans le cercle. Entiers seulement : racine entière, arrondie.

    constexpr uint32_t isqrt(uint32_t v) {
        uint32_t r = 0, bit = 1u << 30;
        while (bit > v) {
            bit >>= 2;
        }
        while (bit) {
            if (v >= r + bit) {
                v -= r + bit;
                r = (r >> 1) + bit;
            } else {
                r >>= 1;
            }
            bit >>= 2;
        }
        return r;
    }

    /// Couverture (0 à 16) du point (cx, cy) du carré de coin r × r, (0, 0) au coin extérieur
    constexpr uint8_t corner_cover(int r, int cx, int cy) {
        const int dx = 2 * (r - cx) - 1, dy = 2 * (r - cy) - 1; // en demi-pixels, du centre de l'arrondi au point
        const uint32_t d64 = 64u * uint32_t(dx * dx + dy * dy); // (8 × distance en px × 2)²
        uint32_t s = isqrt(d64);
        if (d64 - s * s > s) {
            ++s; // 8 × distance, arrondie
        }
        return uint8_t(16 - std::clamp(int(s) + 8 - 16 * r, 0, 16));
    }

    template <int R>
    constexpr std::array<uint8_t, R * R> corner_table() {
        std::array<uint8_t, R * R> t {};
        for (int y = 0; y < R; ++y) {
            for (int x = 0; x < R; ++x) {
                t[y * R + x] = corner_cover(R, x, y);
            }
        }
        return t;
    }

    // Les deux rayons de la feuille de style, calculés une fois ; une pastille (rayon h / 2) à la volée
    constexpr auto corner_small = corner_table<style::radius_small>();
    constexpr auto corner_big = corner_table<style::radius>();
    static_assert(corner_cover(8, 7, 7) == 16 && corner_cover(8, 0, 0) == 0 && corner_cover(12, 0, 11) == 16);

    uint8_t corner(int r, int cx, int cy) {
        if (r == style::radius_small) {
            return corner_small[cy * style::radius_small + cx];
        }
        if (r == style::radius) {
            return corner_big[cy * style::radius + cx];
        }
        return corner_cover(r, cx, cy);
    }

    /// Couverture (0 à 16) du point (x, y) relatif à un corps w × h aux coins de rayon r (ceux de corners) ; 0 dehors
    int cover(int w, int h, int r, uint8_t corners, int x, int y) {
        if (x < 0 || y < 0 || x >= w || y >= h) {
            return 0;
        }
        const bool up = y < r, down = y >= h - r, lft = x < r, rgt = x >= w - r;
        if (!(up || down) || !(lft || rgt)) {
            return 16;
        }
        if (!(corners & (up ? (lft ? MIC_TOP_LEFT : MIC_TOP_RIGHT) : (lft ? MIC_BOT_LEFT : MIC_BOT_RIGHT)))) {
            return 16;
        }
        return corner(r, lft ? x : w - 1 - x, up ? y : h - 1 - y);
    }

    /// Une couleur, ou ce que montre une couleur clé du thème (canvas, glass, screen…) à chaque point
    struct Ink {
        Color c;
        bool key;
        explicit Ink(Color c)
            : c(c)
            , key(theme::is_key(c)) {}
        Color at(int x, int y) const {
            return key ? theme::under(c, x, y) : c;
        }
    };

    /// Couverture (0 à 16) d'un point à la distance r (px) du centre, dans le cercle de rayon edge
    int disc16(float r, float edge) {
        return 16 - std::clamp(int((r - edge + 0.5f) * 16 + 0.5f), 0, 16);
    }

    /// Caractère UTF-8 suivant (un octet invalide donne un caractère que la police remplace par '?')
    /// Les rangées [row0, row1] d'une icône de qoi.data, lues par tranches de chunk : out(x, y, point), relatifs à
    /// l'icône ; false si la lecture s'arrête avant
    template <class Out>
    bool decode_with(qoi::Decoder &decoder, std::span<std::byte> chunk, const img::Resource &res, int row0, int row1, Out &&out) {
        uint32_t offset = res.offset;
        int x = 0, y = 0;
        if (res.w == 0 || row1 < row0) {
            return true;
        }
        for (;;) {
            const size_t n = read_resource(offset, chunk);
            if (n == 0) {
                return false;
            }
            offset += n;
            for (size_t i = 0; i < n; ++i) {
                decoder.push(chunk[i]);
                while (decoder.has_pixel()) {
                    const qoi::Pixel p = decoder.pull_pixel();
                    if (y >= row0) {
                        out(x, y, p);
                    }
                    if (++x == res.w) {
                        x = 0;
                        if (++y > row1) {
                            return true;
                        }
                    }
                }
            }
        }
    }

    /// Les mêmes rangées avec le décodeur du Frame (hors de la pile de l'interface) ; sans lui, un décodeur sur la pile
    /// et des tranches de 32 o (plus de lectures, mêmes points)
    template <class Out>
    bool decode(Frame::Work *work, const img::Resource &res, int row0, int row1, Out &&out) {
        if (work) {
            work->decoder = qoi::Decoder();
            return decode_with(work->decoder, work->chunk, res, row0, row1, out);
        }
        qoi::Decoder decoder;
        std::array<std::byte, 32> chunk;
        return decode_with(decoder, chunk, res, row0, row1, out);
    }

    /// Un point d'icône réduit à 4 bits par canal (r, g, b, a) : la forme gardée par Frame::icon, le même calcul sans
    /// place au tas
    uint16_t to4444(qoi::Pixel p) {
        return uint16_t((p.r >> 4) << 12 | (p.g >> 4) << 8 | (p.b >> 4) << 4 | p.a >> 4);
    }

    /// L'orange des icônes de Prusa (#FF6633 et ses bords fondus vers le blanc) : sa part de blanc, de 0 à 9 ; négatif : une
    /// autre couleur (le jaune et le rouge des drapeaux)
    constexpr int orange(uint16_t q) {
        const int g = q >> 8 & 0x0F, b = q >> 4 & 0x0F;
        return q >> 12 == 0x0F && g > b && g - 6 <= b ? g - 6 : -1;
    }
    static_assert(orange(0xF63F) == 0 && orange(0xF61F) == 0 && orange(0xFB9F) == 5 && orange(0xFC0F) < 0 && orange(0xE23F) < 0 && orange(0xFFFF) < 0);

    constexpr uint8_t max_entries = 48;

} // namespace

// ---- Frame ----

struct Frame::Entry {
    const void *key; ///< msgid ou icône ; nullptr : libellé de Prusa (view)
    string_view_utf8 view;
    uint16_t at; ///< place des octets dans le bloc
    uint16_t len;
    uint16_t tint; ///< icône d'une seule couleur : sa couleur, 4 bits par canal
    bool colour;
};

Frame::Frame(size_t wanted) {
    constexpr size_t table = max_entries * sizeof(Entry);
    for (int i = 0; i < 4 && wanted > table; ++i, wanted = i == 1 ? wanted / 4 * 3 : wanted / 2) {
        if (void *b = frame_alloc(wanted)) {
            block_ = static_cast<uint8_t *>(b);
            size_ = wanted;
            break;
        }
    }
    used_ = table;
    if (block_ && size_ >= used_ + sizeof(Work)) {
        work_ = new (block_ + used_) Work; // juste après la table : aligné comme elle
        used_ += sizeof(Work);
    }
}

Frame::~Frame() {
    free(block_);
}

Frame::Entry *Frame::find(const void *key, const string_view_utf8 *view) {
    Entry *e = reinterpret_cast<Entry *>(block_);
    for (uint8_t i = 0; i < entries_; ++i, ++e) {
        if (view ? !e->key && e->view.is_same_ref(*view) : e->key == key) {
            return e;
        }
    }
    return nullptr;
}

Frame::Entry *Frame::add(const void *key, const string_view_utf8 *view, size_t bytes) {
    if (!block_ || entries_ == max_entries || bytes > size_ - used_) {
        return nullptr;
    }
    Entry *e = reinterpret_cast<Entry *>(block_) + entries_++;
    new (e) Entry { key, view ? *view : string_view_utf8(), uint16_t(used_), uint16_t(bytes), 0, false };
    used_ += bytes;
    loaded_ = true;
    return e;
}

std::span<const char> Frame::chars(Text t) {
    switch (t.kind()) {
    case Text::Kind::ram:
#ifdef UNITTESTS
        if (t.chars() && test_ram) {
            return test_ram(t.chars());
        }
#endif
        return t.chars() ? std::span<const char>(t.chars(), strlen(t.chars())) : std::span<const char>();
    case Text::Kind::msgid:
    case Text::Kind::view: {
        const bool is_view = t.kind() == Text::Kind::view;
        const char *const key = is_view ? nullptr : t.chars();
        if (!is_view && !key) {
            return {};
        }
        string_view_utf8 text = t.view();
        const string_view_utf8 *view = is_view ? &text : nullptr;
        if (const Entry *e = find(key, view)) {
            return { reinterpret_cast<const char *>(block_ + e->at), e->len };
        }
        if (!is_view) {
            text = translate(key);
        }
        // Dans le bloc, à sa place libre, s'il y tient entier ; sinon dans scratch_. La copie coupe sans le dire : coupée,
        // elle rend room - 1 ; gardé coupé, le texte l'était dans toutes les bandes (« Ac » pour « Accueil », T134)
        if (block_ && entries_ < max_entries && size_ > used_ + 1) {
            char *at = reinterpret_cast<char *>(block_ + used_);
            const size_t room = std::min<size_t>(size_ - used_, UINT16_MAX);
            const size_t n = text.copyBytesToRAM(at, room);
            if (n + 1 < room && add(key, view, n)) {
                return { at, n };
            }
        }
        return { scratch_.data(), text.copyToRAM(scratch_.data(), scratch_.size()) };
    }
    default:
        return {};
    }
}

Frame::Icon Frame::icon(const img::Resource &res) {
    if (const Entry *e = find(&res, nullptr)) {
        return { block_ + e->at, res.w, res.h, e->colour, e->tint };
    }
    const size_t count = size_t(res.w) * res.h;
    Entry *e = add(&res, nullptr, 2 * count);
    if (!e) {
        return {};
    }
    uint8_t *d = block_ + e->at;
    const bool ok = decode(work_, res, 0, res.h - 1, [&](int x, int y, qoi::Pixel p) {
        const size_t i = size_t(y) * res.w + x;
        const uint16_t q = to4444(p);
        d[2 * i] = uint8_t(q >> 8);
        d[2 * i + 1] = uint8_t(q);
    });
    if (!ok) {
        --entries_; // sans place gardée : relue à chaque bande, mêmes points (ou aussi peu)
        used_ -= 2 * count;
        return {};
    }
    // Une seule couleur (la plupart des icônes : blanches, d'une teinte) : sa couverture seule, 4 bits par point
    bool single = true, seen = false;
    uint16_t tint = 0;
    for (size_t i = 0; i < count && single; ++i) {
        if (d[2 * i + 1] & 0x0F) {
            const uint16_t rgb = uint16_t(d[2 * i] << 4 | d[2 * i + 1] >> 4);
            single = !seen || rgb == tint;
            tint = rgb;
            seen = true;
        }
    }
    if (single) {
        for (size_t i = 0; i < count; ++i) { // en place : le quartet i va dans l'octet i / 2, déjà lu
            const uint8_t a = d[2 * i + 1] & 0x0F;
            d[i / 2] = i & 1 ? uint8_t((d[i / 2] & 0xF0) | a) : uint8_t(a << 4);
        }
        e->len = uint16_t((count + 1) / 2);
        used_ -= 2 * count - e->len;
    }
    e->colour = !single;
    e->tint = tint;
    return { d, res.w, res.h, e->colour, tint };
}

// ---- Canvas ----

Canvas::Canvas(Rect16 band, uint8_t *px, Rect16 clip, Frame &frame)
    : band_(band)
    , px_(px)
    , clip_(clip.Intersection(band))
    , frame_(frame) {}

void Canvas::background(Ground ground) {
    ground_ = ground;
    if (clip_.IsEmpty() || !px_) {
        return;
    }
    const Color &key = ground == Ground::illustration ? style::canvas : style::screen;
    for (int y = clip_.Top(); y <= clip_.Bottom(); ++y) {
        theme::fill(at(clip_.Left(), y), Rect16(clip_.Left(), y, clip_.Width(), 1), key);
    }
    wrote(clip_.Width() * clip_.Height());
}

namespace {
    /// Les points [x0, x1] de la rangée p (déjà au point x0)
    void span(uint8_t *p, int x0, int x1, int y, const Ink &ink, uint8_t alpha) {
        if (x1 < x0) {
            return;
        }
        wrote(x1 - x0 + 1);
        if (alpha == 255) {
            if (ink.key) {
                theme::fill(p, Rect16(int16_t(x0), int16_t(y), uint16_t(x1 - x0 + 1), 1), ink.c); // une rangée d'un coup, pas theme::under à chaque point
            } else {
                theme::flat(p, x1 - x0 + 1, ink.c);
            }
            return;
        }
        for (int x = x0; x <= x1; ++x, p += 3) {
            mix(p, ink.at(x, y), alpha);
        }
    }
} // namespace

void Canvas::fill(Rect16 r, Color c) {
    fill(r, c, 255);
}

void Canvas::fill(Rect16 r, Color c, uint8_t alpha) {
    const Rect16 v = r.Intersection(clip_);
    if (v.IsEmpty() || !alpha || !px_) {
        return;
    }
    DRAWN(.kind = Drawn::Kind::surface, .rect = r, .clip = clip_);
    const Ink ink(c);
    const auto [left, top, right, bottom] = Edges(v);
    for (int y = top; y <= bottom; ++y) {
        span(at(left, y), left, right, y, ink, alpha);
    }
}

void Canvas::round(Rect16 r, uint8_t radius, Color c) {
    round(r, radius, c, 255);
}

void Canvas::round(Rect16 r, uint8_t radius, Color c, uint8_t alpha, uint8_t corners) {
    const Rect16 v = r.Intersection(clip_);
    if (v.IsEmpty() || !alpha || !px_) {
        return;
    }
    DRAWN(.kind = Drawn::Kind::surface, .rect = r, .clip = clip_);
    const int w = r.Width(), h = r.Height();
    const int rad = std::min({ int(radius), w / 2, h / 2 });
    const Ink ink(c);
    const int mid0 = r.Left() + rad, mid1 = r.Left() + w - 1 - rad; // entre les coins, la rangée est pleine
    const auto [left, top, right, bottom] = Edges(v);
    const int a = std::max(left, mid0), b = std::min(right, mid1);
    for (int y = top; y <= bottom; ++y) {
        const int yy = y - r.Top();
        if (yy >= rad && yy < h - rad) {
            span(at(left, y), left, right, y, ink, alpha);
            continue;
        }
        // Une rangée des coins : le coin gauche, le milieu plein, le coin droit
        const bool up = yy < rad;
        const int cy = up ? yy : h - 1 - yy;
        const auto edge = [&](int x, bool rounded, int cx) {
            if (const int k = rounded ? corner(rad, cx, cy) : 16) {
                mix(at(x, y), ink.at(x, y), scaled(alpha, k));
                wrote(1);
            }
        };
        for (int x = left; x <= right && x < mid0; ++x) {
            edge(x, corners & (up ? MIC_TOP_LEFT : MIC_BOT_LEFT), x - r.Left());
        }
        if (a <= b) {
            span(at(a, y), a, b, y, ink, alpha);
        }
        for (int x = std::max(left, mid1 + 1); x <= right; ++x) {
            edge(x, corners & (up ? MIC_TOP_RIGHT : MIC_BOT_RIGHT), r.Left() + w - 1 - x);
        }
    }
}

void Canvas::border(Rect16 r, uint8_t radius, Color c, uint8_t width) {
    const Rect16 v = r.Intersection(clip_);
    if (v.IsEmpty() || !width || !px_) {
        return;
    }
    const int w = r.Width(), h = r.Height();
    if (2 * width >= std::min(w, h)) {
        round(r, radius, c);
        return;
    }
    DRAWN(.kind = Drawn::Kind::surface, .rect = r, .clip = clip_);
    const int rad = std::min({ int(radius), w / 2, h / 2 });
    const int iw = w - 2 * width, ih = h - 2 * width, ir = std::min({ std::max(rad - width, 0), iw / 2, ih / 2 });
    const Ink ink(c);
    // Hors des rangées du trou : la rangée du rectangle arrondi ; dans le trou : les bords gauche et droit seulement,
    // jusqu'à la fin de l'arrondi intérieur
    const int left_end = std::min(w, width + ir), right_start = std::max(left_end, w - width - ir);
    const auto [left, top, right, bottom] = Edges(v);
    for (int y = top; y <= bottom; ++y) {
        const int yy = y - r.Top();
        const bool hole = yy >= width && yy < h - width;
        for (int x = left; x <= right; ++x) {
            const int xx = x - r.Left();
            if (hole && xx >= left_end && xx < right_start) {
                x = r.Left() + right_start - 1; // saute le trou
                continue;
            }
            const int k = cover(w, h, rad, MIC_ALL_CORNERS, xx, yy) - (hole ? cover(iw, ih, ir, MIC_ALL_CORNERS, xx - width, yy - width) : 0);
            if (k > 0) {
                mix(at(x, y), ink.at(x, y), scaled(255, k));
                wrote(1);
            }
        }
    }
}

Blank blank(std::string_view s, style::FontRole role) {
    if (s.empty()) {
        return {};
    }
    const font::Widths f = font::widths(role);
    const Drawings d = drawings(role);
    size_t first = 0, last = s.size() - 1;
    while (last && (uint8_t(s[last]) & 0xC0) == 0x80) {
        --last; // au début de la dernière lettre
    }
    const size_t a = text::next_glyph(f, s, first), b = text::next_glyph(f, s, last);
    const bool digit = f.chars[b] >= '0' && f.chars[b] <= '9';
    const auto faint = [&d](const font::Box &g, int x) { // la colonne x de la lettre, à peine teintée, ne se voit pas (« r »)
        for (int y = 0; y < g.h; ++y) {
            const int n = y * g.w + x;
            if ((n & 1 ? d.bits[g.at + (n >> 1)] & 0x0F : d.bits[g.at + (n >> 1)] >> 4) >= 8) {
                return 0;
            }
        }
        return g.w ? 1 : 0; // une espace : rien à voir
    };
    const font::Box &l = d.box[a], &r = d.box[b];
    return { l.left + faint(l, 0), digit && s.size() > 1 ? 1 : f.advance[b] - r.left - r.w + faint(r, r.w - 1) };
}

void Canvas::text(Rect16 r, Text t, style::FontRole font, Color fg, Align_t align) {
    if (t.empty() || !touches(r)) {
        return;
    }
    text(r, frame_.chars(t), font, fg, align);
}

void Canvas::text(Rect16 r, std::span<const char> utf8, style::FontRole role, Color fg, Align_t align) {
    if (!px_ || !touches(r) || utf8.empty()) {
        return;
    }
    Rect16 box = line_box(r, 1, role, align);
    if (box.Top() > clip_.Bottom() || box.Bottom() < clip_.Top()) {
        return; // pas dans cette bande : le texte n'est pas même mesuré
    }
    const std::string_view s(utf8.data(), utf8.size());
    const text::Fit fit = text::fit(s, r.Width(), role); // coupé au caractère près
    if (!fit.bytes) {
        return;
    }
    box = line_box(r, fit.width, role, align);
    if (align.Horizontal() == Align_t::horizontal::center) {
        box = Rect16(int16_t(blank(s.substr(0, fit.bytes), role).left_in(r, fit.width)), box.Top(), box.Width(), box.Height());
    }
#ifdef UNITTESTS
    if (test_text && !test_text(box, fg, role, utf8)) {
        return;
    }
#endif
    const Rect16 shown = box.Intersection(r).Intersection(clip_);
    if (shown.IsEmpty()) {
        return;
    }
    DRAWN(.kind = Drawn::Kind::text, .rect = box, .clip = clip_, .text = utf8.first(fit.bytes), .font = role, .middle = align.Horizontal() == Align_t::horizontal::center ? std::optional(r) : std::nullopt);
    frame_.note_heavy();
    const Edges v(shown);
    // Couverture de la lettre l (0 à 15) : le point devient ((15 - l) × dessous + l × fg) / 15, contre le vrai point de
    // la bande (le verre, l'illustration)
    const font::Widths f = font::widths(role);
    const Drawings d = drawings(role);
    int gx = box.Left();
    const int line = box.Top();
    for (size_t i = 0; i < fit.bytes && gx <= v.right;) {
        const size_t k = text::next_glyph(f, s, i);
        const font::Box &b = d.box[k];
        const int left = gx + b.left, top = line + b.top;
        gx += f.advance[k];
        const int x0 = std::max<int>(left, v.left), x1 = std::min<int>(left + b.w - 1, v.right);
        const int y0 = std::max<int>(top, v.top), y1 = std::min<int>(top + b.h - 1, v.bottom);
        if (x1 < x0) {
            continue;
        }
        const uint8_t *bits = d.bits + b.at;
        for (int y = y0; y <= y1; ++y) {
            int n = (y - top) * b.w + x0 - left; // numéro du point (x, y) dans la lettre
            uint8_t *q = at(x0, y);
            for (int x = x0; x <= x1; ++x, ++n, q += 3) {
                const int l = n & 1 ? bits[n >> 1] & 0x0F : bits[n >> 1] >> 4;
                if (l == 15) {
                    put(q, fg);
                } else if (l) {
                    q[0] = uint8_t(((15 - l) * q[0] + l * fg.b) / 15);
                    q[1] = uint8_t(((15 - l) * q[1] + l * fg.g) / 15);
                    q[2] = uint8_t(((15 - l) * q[2] + l * fg.r) / 15);
                }
            }
            wrote(x1 - x0 + 1);
        }
    }
}

void Canvas::icon(point_i16_t at_, const img::Resource &res, IconLook look) {
    const Rect16 box(at_, res.w, res.h);
    if (!touches(box)) {
        return;
    }
    if (!px_) {
        frame_.icon(res);
        return;
    }
    DRAWN(.kind = Drawn::Kind::icon, .rect = box, .clip = clip_, .icon = &res);
    const ropfn rop { .swap_bw = look == IconLook::black ? has_swapped_bw::yes : has_swapped_bw::no, .shadow = is_shadowed::no };
    const bool themed = look != IconLook::black && style::accent != style::classic.accent; // Classique garde l'orange de Prusa, au point près
    each_icon_point(box, res, [&](int x, int y, uint16_t q) {
        qoi::Pixel p { uint8_t((q >> 12) * 17), uint8_t((q >> 8 & 0x0F) * 17), uint8_t((q >> 4 & 0x0F) * 17), uint8_t((q & 0x0F) * 17) };
        if (look == IconLook::black) {
            p = qoi::transform::apply_rop(p, rop);
        }
        Color c = Color::from_rgb(p.r, p.g, p.b);
        if (const int white = themed ? orange(q) : -1; white >= 0) {
            c = white ? Color::mix(style::accent, COLOR_WHITE, uint8_t(255 * white / 9)) : style::accent;
        }
        mix(at(x, y), c, look == IconLook::dimmed ? p.a / 3 : p.a); // éteinte : presque fondue, couleurs comprises, comme son texte
    });
}

void Canvas::icon(point_i16_t at_, const img::Resource &res, Color tint) {
    const Rect16 box(at_, res.w, res.h);
    if (!touches(box)) {
        return;
    }
    if (!px_) {
        frame_.icon(res);
        return;
    }
    DRAWN(.kind = Drawn::Kind::icon, .rect = box, .clip = clip_, .icon = &res);
    each_icon_point(box, res, [&](int x, int y, uint16_t q) {
        const int l = (q >> 12) + (q >> 8 & 0x0F) + (q >> 4 & 0x0F); // luminance, 0 à 45
        const auto ch = [l](uint8_t v) { return uint8_t(v * l / 45); };
        mix(at(x, y), Color::from_rgb(ch(tint.r), ch(tint.g), ch(tint.b)), uint8_t((q & 0x0F) * 17));
    });
}

Canvas Canvas::within(Rect16 r) const {
    Canvas c = *this;
    c.clip_ = clip_.Intersection(r);
    return c;
}

Canvas Canvas::lowered(int16_t dy) const {
    const auto up = [dy](Rect16 r) { return Rect16(r.Left(), int16_t(r.Top() - dy), r.Width(), r.Height()); };
    Canvas c = *this;
    c.band_ = up(band_); // mêmes points en mémoire, d'autres coordonnées
    c.clip_ = up(clip_);
    return c;
}

template <class Dot>
void Canvas::each_icon_point(Rect16 box, const img::Resource &res, Dot &&paint) {
    frame_.note_heavy();
    const Rect16 v = box.Intersection(clip_);
    const auto [left, top, right, bottom] = Edges(v);
    const int box_left = box.Left(), box_top = box.Top();
    const auto dot = [&](int x, int y, uint16_t q) {
        if (q & 0x0F) {
            paint(x, y, q);
            wrote(1);
        }
    };
    const Frame::Icon kept = frame_.icon(res);
    if (kept.px) {
        for (int y = top; y <= bottom; ++y) {
            for (int x = left; x <= right; ++x) {
                const size_t i = size_t(y - box_top) * res.w + (x - box_left);
                const uint16_t q = kept.colour ? uint16_t(kept.px[2 * i] << 8 | kept.px[2 * i + 1])
                                               : uint16_t(kept.tint << 4 | (i & 1 ? kept.px[i / 2] & 0x0F : kept.px[i / 2] >> 4));
                dot(x, y, q);
            }
        }
        return;
    }
    decode(frame_.work(), res, top - box_top, bottom - box_top, [&](int ix, int iy, qoi::Pixel p) {
        const int x = box_left + ix;
        if (x >= left && x <= right) {
            dot(x, box_top + iy, to4444(p));
        }
    });
}

void Canvas::spool(point_i16_t at_, const spool::Look &look, uint8_t d, std::optional<Color> ring) {
    const int out = ring ? d + 4 : d; // anneau de 2 px, même centre que la bobine
    const Rect16 box(at_.x - (ring ? 2 : 0), at_.y - (ring ? 2 : 0), uint16_t(out), uint16_t(out));
    if (!px_ || !touches(box) || !d) {
        return;
    }
    DRAWN(.kind = Drawn::Kind::spool, .rect = box, .clip = clip_);
    const Rect16 v = box.Intersection(clip_);
    const spool::Disc disc(look, d);
    const auto [left, top, right, bottom] = Edges(v);
    for (int y = top; y <= bottom; ++y) {
        uint8_t *p = at(left, y);
        const int dy = 2 * (y - box.Top()) + 1 - out; // en demi-points, les carrés restent entiers
        for (int x = left; x <= right; ++x, p += 3) {
            const int dx = 2 * (x - box.Left()) + 1 - out, square = dx * dx + dy * dy;
            if (square >= (out + 1) * (out + 1)) {
                continue; // un coin, hors du disque
            }
            const float r = std::sqrt(float(square)) * 0.5f;
            Color under = get(p);
            if (ring && r + 0.5f >= d / 2) {
                under = spool::edge_color(r, out / 2, *ring, under);
            }
            put(p, disc.at_radius(r, under));
        }
    }
    if (const auto angle = motion::turn_angle(box)) { // son filament se charge ou se décharge : trois rayons tournent
        struct Spokes {
            std::array<std::array<int16_t, 2>, 3> to; ///< direction de chaque rayon × 256
            int x, y, inner, outer, half; ///< le centre et les distances, en demi-points × 256
        } k { {}, 2 * at_.x + d - 1, 2 * at_.y + d - 1, d * 87, d * 210, d * 27 };
        for (int i = 0; i < 3; ++i) {
            const float a = float(*angle + 120 * i) * (std::numbers::pi_v<float> / 180);
            k.to[i] = { int16_t(256 * std::sin(a)), int16_t(-256 * std::cos(a)) };
        }
        pixels(
            box, [](const void *ctx, int x, int y, Color under) {
                const Spokes &s = *static_cast<const Spokes *>(ctx);
                const int dx = 2 * x - s.x, dy = 2 * y - s.y;
                for (const auto &[ux, uy] : s.to) {
                    const int along = dx * ux + dy * uy;
                    if (along > s.inner && along < s.outer) {
                        if (std::abs(dx * uy - dy * ux) < s.half) {
                            return spool::shade(spool::shade(under));
                        }
                    }
                }
                return under;
            },
            &k);
    }
    wrote(v.Width() * v.Height());
}

void Canvas::ring(Rect16 box, uint8_t width, Color track, Color arc, uint16_t from_deg, uint16_t sweep_deg) {
    const int d = std::min<int>(box.Width(), box.Height());
    const Rect16 square(box.Left() + (box.Width() - d) / 2, box.Top() + (box.Height() - d) / 2, uint16_t(d), uint16_t(d));
    if (!px_ || !touches(square)) {
        return;
    }
    DRAWN(.kind = Drawn::Kind::spool, .rect = square, .clip = clip_);
    const Rect16 v = square.Intersection(clip_);
    const float outer = d / 2.0f, inner = outer - width;
    const auto [left, top, right, bottom] = Edges(v);
    for (int y = top; y <= bottom; ++y) {
        for (int x = left; x <= right; ++x) {
            const int lx = x - square.Left(), ly = y - square.Top();
            const float r = spool::radius_in_square(lx, ly, d);
            const int k = disc16(r, outer) - disc16(r, inner);
            if (k <= 0) {
                continue;
            }
            // Angle depuis le haut, dans le sens des aiguilles d'une montre, en degrés entiers
            float a = std::atan2(float(2 * lx + 1 - d), float(d - 2 * ly - 1));
            if (a < 0) {
                a += 2 * std::numbers::pi_v<float>;
            }
            const int deg = std::min(359, int(a * (180 / std::numbers::pi_v<float>)));
            const bool on_arc = ((deg - int(from_deg)) % 360 + 360) % 360 < int(sweep_deg);
            mix(at(x, y), on_arc ? arc : track, scaled(255, k));
            wrote(1);
        }
    }
}

void Canvas::line(point_i16_t a, point_i16_t b, uint8_t width, Color c) {
    const float half = width / 2.0f;
    const int pad = int(half) + 1;
    const Rect16 box = Rect16::fromLTRB(int16_t(std::min(a.x, b.x) - pad), int16_t(std::min(a.y, b.y) - pad), int16_t(std::max(a.x, b.x) + pad + 1), int16_t(std::max(a.y, b.y) + pad + 1));
    const Rect16 v = box.Intersection(clip_);
    if (v.IsEmpty() || !width || !px_) {
        return;
    }
    // Couverture d'un point : sa distance au segment, comparée à la demi-largeur (comme disc16 pour l'anneau)
    const float dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
    const auto [left, top, right, bottom] = Edges(v);
    for (int y = top; y <= bottom; ++y) {
        for (int x = left; x <= right; ++x) {
            const float px = x - a.x, py = y - a.y;
            const float t = len2 > 0 ? std::clamp((px * dx + py * dy) / len2, 0.0f, 1.0f) : 0.0f;
            const float ex = px - t * dx, ey = py - t * dy;
            if (const int k = disc16(std::sqrt(ex * ex + ey * ey), half); k > 0) {
                mix(at(x, y), c, scaled(255, k));
                wrote(1);
            }
        }
    }
}

void Canvas::pixels(Rect16 r, PixelFn fn, const void *ctx) {
    const Rect16 v = r.Intersection(clip_);
    if (v.IsEmpty() || !fn || !px_) {
        return;
    }
    const auto [left, top, right, bottom] = Edges(v);
    for (int y = top; y <= bottom; ++y) {
        uint8_t *p = at(left, y);
        for (int x = left; x <= right; ++x, p += 3) {
            put(p, fn(ctx, x, y, get(p)));
        }
    }
    wrote(v.Width() * v.Height());
}

void Canvas::rows(Rect16 r, RowFn fn, const void *ctx) {
    const Rect16 v = r.Intersection(clip_);
    if (v.IsEmpty() || !px_) {
        return;
    }
    const auto [left, top, right, bottom] = Edges(v);
    for (int y = top; y <= bottom; ++y) {
        fn(ctx, at(left, y), left, right, y);
    }
    wrote(v.Width() * v.Height());
}

// ---- Rendu ----

namespace {
    struct Job {
        Paint paint;
        const void *model;
        Frame *frame;
        Rect16 rect;
        int *ahead; ///< prochaine ligne à repérer
    };

    void fill_band(const void *ctx, uint8_t *out, Rect16 band) {
        const Job &j = *static_cast<const Job *>(ctx);
        Canvas c(band, out, band.Intersection(j.rect), *j.frame);
        j.paint(c, j.model);

        // Pendant que la bande d'avant part, un texte ou une icône des 64 lignes suivantes est lu dans la mémoire externe, si
        // celle-ci n'en montre pas (vite calculée) : tous ceux d'une rangée se lisaient à sa première ligne, et l'écran attendait
        constexpr int step = 8, reach = 64, tall = 32;
        *j.ahead = std::max(*j.ahead, band.Bottom() + 1);
        if (!j.frame->take_heavy() && j.rect.Height() > tall && *j.ahead <= std::min<int>(j.rect.Bottom(), band.Bottom() + reach)) {
            const Rect16 line(j.rect.Left(), int16_t(*j.ahead), j.rect.Width(), 1);
            j.frame->take_loaded();
            Canvas scout(line, nullptr, line, *j.frame);
            j.paint(scout, j.model);
            if (!j.frame->take_loaded()) {
                *j.ahead += step;
            }
        }
    }
} // namespace

size_t render(Rect16 rect, Paint paint, const void *model, Sink sink) {
    rect = rect.Intersection(style::screen_rect);
    if (rect.IsEmpty() || !paint || !sink) {
        return 0;
    }
    Frame frame;
    int ahead = 0;
    const Job job { paint, model, &frame, rect, &ahead };
    sink(rect, fill_band, &job);
    return frame.size();
}

size_t render(Rect16 rect, Paint paint, const void *model, Sink sink, const Holes &holes) {
    rect = rect.Intersection(style::screen_rect);
    if (rect.IsEmpty() || !paint || !sink) {
        return 0;
    }
    Frame frame;
    int ahead = 0;
    Job job { paint, model, &frame, rect, &ahead };
    const auto piece = [&](int x0, int y0, int x1, int y1) { // [x0, x1) × [y0, y1)
        if (x1 > x0 && y1 > y0) {
            job.rect = Rect16(int16_t(x0), int16_t(y0), uint16_t(x1 - x0), uint16_t(y1 - y0));
            sink(job.rect, fill_band, &job);
        }
    };
    // Les trous dans rect, de gauche à droite
    std::array<Rect16, max_holes> h;
    std::array<uint8_t, max_holes> index;
    size_t n = 0;
    for (size_t i = 0; i < holes.rects.size() && n < max_holes && holes.paint; ++i) {
        if (const Rect16 r = holes.rects[i].Intersection(rect); !r.IsEmpty()) {
            size_t k = n++;
            for (; k > 0 && h[k - 1].Left() > r.Left(); --k) {
                h[k] = h[k - 1];
                index[k] = index[k - 1];
            }
            h[k] = r;
            index[k] = uint8_t(i);
        }
    }
    // Bandes de bord en bord des trous ; dans une bande, les morceaux entre les trous qui la traversent. Un trou est peint
    // dans sa première bande, après le morceau à sa gauche
    const int right = rect.Right() + 1, bottom = rect.Bottom() + 1;
    for (int y0 = rect.Top(); y0 < bottom;) {
        int y1 = bottom;
        for (size_t k = 0; k < n; ++k) {
            for (const int e : { int(h[k].Top()), h[k].Bottom() + 1 }) {
                if (e > y0) {
                    y1 = std::min(y1, e);
                }
            }
        }
        int x = rect.Left();
        for (size_t k = 0; k < n; ++k) {
            if (h[k].Top() <= y0 && h[k].Bottom() + 1 >= y1) {
                piece(x, y0, h[k].Left(), y1);
                if (h[k].Top() == y0) {
                    holes.paint(holes.ctx, index[k]);
                }
                x = std::max(x, h[k].Right() + 1);
            }
        }
        piece(x, y0, right, y1);
        y0 = y1;
    }
    return frame.size();
}

} // namespace od3d::ui
