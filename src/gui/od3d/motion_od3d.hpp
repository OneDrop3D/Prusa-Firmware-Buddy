/// @file
/// OneDrop3D (25/12) : les animations de l'interface, en un seul endroit : une horloge, une courbe (départ vif, arrivée
/// douce), trois durées, un nombre fixe de mouvements, aucune allocation. Mode d'emploi : doc/od3d/STYLE.md §6 ter.
///
/// follow() : un composant dit la valeur à montrer (interrupteur, barre, anneau, chiffre, coche, repère d'onglet) et reçoit
/// celle de l'instant. Il ne garde rien : la valeur montrée est ici, par propriétaire et par rectangle. Rien ne change pendant
/// un dessin (toutes ses bandes voient le même instant) ; entre deux dessins, step() avance l'horloge et ne marque que les
/// points qui bougent. La lumière d'une cible s'allume et s'éteint d'un coup : elle partait une ligne sur quatre à la fois, et
/// une interface occupée la laissait rayée à l'écran (essai du 26/12)
///
/// Un dessin entier ne s'anime jamais, un nouveau contact finit tout (finish), et `on` faux (réglage, écran éteint, file de
/// mouvements basse) rend le dessin d'avant, point pour point. Tout est ici, en ligne : le banc d'images compile les
/// composants sans autre fichier ; ce qui lit l'imprimante est dans motion_od3d.cpp.
#pragma once

#include "canvas_od3d.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <utility>

namespace od3d::motion {

inline constexpr uint16_t quick = 80, medium = 140, slow = 220; ///< les trois durées [ms]
inline constexpr uint16_t frame_ms = 20; ///< d'une image à la suivante, au moins
inline constexpr uint16_t late_ms = 120; ///< image plus en retard que cela : tout saute à la fin
inline constexpr uint16_t turn_ms = 80; ///< d'une image à la suivante, une bobine qui tourne
inline constexpr uint8_t turn_steps = 10; ///< images d'un tiers de tour (trois rayons : la même image tous les tiers)
/// What::rows : l'épaisseur du trait, et ce qui avance dessus
inline constexpr int16_t row_h = 2, row_head = 12; // style: la buse du passage d'un modèle à l'autre
inline constexpr size_t max_moves = 16;

/// La courbe : t et le résultat de 0 à 256 ; 1 - (1 - t)³
constexpr int ease(int t) {
    const int rest = 256 - t;
    return 256 - rest * rest / 256 * rest / 256;
}
static_assert(ease(0) == 0 && ease(128) == 224 && ease(256) == 256);

/// Qui dessine : la page, la feuille, la liste, la barre d'onglets. mark : ce rectangle est à redessiner
struct Owner {
    void *who = nullptr;
    void (*mark)(void *who, Rect16 r) = nullptr;
};

enum class What : uint8_t {
    none,
    toggle, ///< 0 à 256 : la course du bouton
    bar, ///< bord droit du remplissage, en px depuis la gauche
    arc, ///< degrés
    number, ///< la valeur écrite
    check, ///< px de la coche déjà tracés
    marker, ///< repère de l'onglet, en px : gardé d'un écran à l'autre
    rows, ///< un trait qui monte ou descend, sa rangée depuis le haut ; à vitesse constante (even)
    burst, ///< 0 à 256 : un éclat, qui efface tout son rectangle à chaque image
};

/// Un mouvement à l'instant du dessin
struct Shown {
    int from, to;
    int t; ///< 0 à 256 ; 256 : arrivé

    constexpr bool moving() const { return t < 256; }
    constexpr int at(int time) const { return from + (to - from) * ease(std::clamp(time, 0, 256)) / 256; }
    constexpr int now() const { return at(t); }
    constexpr int even() const { return from + (to - from) * t / 256; } ///< à vitesse constante : une imprimante, une chute
    // Une goutte : le bord de devant part et arrive le premier, celui de derrière le rattrape
    constexpr int front() const { return at(t * 3 / 2); }
    constexpr int back() const { return at(t * 3 / 2 - 128); }
};

namespace detail {
    struct Move {
        Owner owner;
        Rect16 rect;
        uint32_t start = 0;
        int16_t from = 0, to = 0;
        uint16_t ms = 0;
        uint16_t left = 0; ///< 256 - t ; 0 : arrivé
        What what = What::none;
        bool armed = false; ///< partie pendant un dessin : son horloge démarre au tour suivant

        constexpr Shown shown() const { return { from, to, 256 - left }; }
    };

    /// La bobine qui tourne : une seule à la fois
    struct Turn {
        Owner owner;
        Rect16 card; ///< sa carte, donnée par l'écran
        Rect16 spool; ///< la part de la bobine où ses rayons passent, trouvée au dessin
        uint32_t last = 0;
        int8_t way = 0; ///< +1 : se charge, -1 : se décharge, 0 : aucune
        uint8_t step = 0;
    };

    struct Engine {
        std::array<Move, max_moves> moves;
        Turn turn;
        Owner drawing; ///< le dessin en cours
        uint32_t last = 0; ///< dernière image
        bool whole = false; ///< le dessin en cours est entier
        bool crowded = false; ///< une valeur a été oubliée faute de place : une coche neuve n'est plus sûre d'être neuve
        bool on = false; ///< les animations sont permises
    };
    inline Engine engine;

    inline void mark(const Owner &o, Rect16 r) {
        if (o.mark && !r.IsEmpty()) {
            o.mark(o.who, r);
        }
    }

    /// Les points qui changent entre deux instants d'un mouvement
    inline Rect16 changed(const Move &m, const Shown &was) {
        const Shown is = m.shown();
        const auto columns = [&m](int a, int b) { return Rect16(int16_t(m.rect.Left() + a), m.rect.Top(), uint16_t(b - a), m.rect.Height()).Intersection(m.rect); };
        switch (m.what) {
        case What::bar:
            return columns(std::min(was.now(), is.now()), std::max(was.now(), is.now()));
        case What::marker:
            return columns(std::min({ was.front(), was.back(), is.front(), is.back() }), std::max({ was.front(), was.back(), is.front(), is.back() }) + style::marker_w);
        case What::rows: {
            const int top = std::min(was.even(), is.even()) - row_head, bottom = std::max(was.even(), is.even()) + row_h;
            return Rect16(m.rect.Left(), int16_t(m.rect.Top() + top), m.rect.Width(), uint16_t(bottom - top)).Intersection(m.rect);
        }
        case What::toggle:
        case What::burst:
            return m.rect;
        default:
            return was.now() == is.now() && is.moving() ? Rect16() : m.rect;
        }
    }

    inline void go(Move &m, int t) {
        const Shown was = m.shown();
        m.left = uint16_t(256 - std::clamp(t, 0, 256));
        mark(m.owner, changed(m, was));
    }
} // namespace detail

/// Le temps d'un dessin : ses composants peuvent s'animer. whole : le dessin est entier, tout y est à sa place finale
class Drawing {
public:
    Drawing(Owner owner, bool whole)
        : was(detail::engine.drawing)
        , was_whole(detail::engine.whole) {
        detail::engine.drawing = owner;
        detail::engine.whole = whole;
        if (whole) {
            for (detail::Move &m : detail::engine.moves) {
                if (m.owner.who == owner.who && m.what != What::marker) {
                    m = {};
                }
            }
            detail::engine.crowded = false;
        }
    }
    ~Drawing() {
        detail::engine.drawing = was;
        detail::engine.whole = was_whole;
    }
    Drawing(const Drawing &) = delete;
    Drawing &operator=(const Drawing &) = delete;

private:
    Owner was;
    bool was_whole;
};

/// La valeur à montrer maintenant pour to, dans rect (tout ce que le composant peint quand elle change)
inline Shown follow(What what, Rect16 rect, int to, uint16_t ms) {
    detail::Engine &e = detail::engine;
    const Shown still { to, to, 256 };
    if (!e.drawing.who) {
        return still; // hors d'un écran (banc d'images) : le dessin final
    }
    const bool everywhere = what == What::marker; // gardé quand son écran se ferme
    auto m = std::ranges::find_if(e.moves, [&](const detail::Move &k) { return k.what == what && (everywhere || (k.owner.who == e.drawing.who && k.rect == rect)); });
    if (m == e.moves.end()) {
        m = std::ranges::find(e.moves, What::none, &detail::Move::what);
        if (m == e.moves.end()) {
            m = std::ranges::find_if(e.moves, [](const detail::Move &k) { return !k.left && k.what != What::marker; });
            e.crowded = true;
            if (m == e.moves.end()) {
                return still;
            }
        }
        *m = {};
        m->what = what;
        m->to = int16_t(to);
        if (what == What::check && !e.whole && !e.crowded) {
            m->to = 0; // elle n'y était pas : elle se trace
        }
        m->from = m->to;
    }
    m->owner = e.drawing;
    m->rect = rect;
    if (m->to != to) {
        const bool back = what == What::number && to < m->to; // un compte à rebours déborderait de la place de son arrivée
        m->from = int16_t(m->shown().now());
        m->to = int16_t(to);
        m->ms = ms;
        m->armed = e.on && !back;
        m->left = m->armed ? uint16_t(256 - 256 * frame_ms / ms) : 0; // le premier dessin bouge déjà
    }
    return m->shown();
}

/// Un mouvement de owner touche r (sa valeur se repeint seule, sans son fond)
inline bool moving(const void *who, Rect16 r) {
    return std::ranges::any_of(detail::engine.moves, [&](const detail::Move &m) { return m.left && m.owner.who == who && m.rect.HasIntersection(r); });
}

/// La bobine de la carte card tourne (way : +1 se charge, -1 se décharge) ; 0 : celle de owner s'arrête. À rappeler à
/// chaque LOOP
inline void turn(Owner owner, Rect16 card, int way) {
    detail::Turn &t = detail::engine.turn;
    if (!way || !detail::engine.on) {
        if (t.way && t.owner.who == owner.who) {
            const Rect16 spool = t.spool;
            t = {};
            detail::mark(owner, spool); // sans ses rayons
        }
        return;
    }
    if (t.way && t.owner.who == owner.who && t.card == card) {
        t.way = int8_t(way);
        return;
    }
    if (t.way) {
        detail::mark(t.owner, t.spool);
    }
    t = { .owner = owner, .card = card, .spool = {}, .last = detail::engine.last, .way = int8_t(way), .step = 0 };
    detail::mark(owner, card); // la bobine s'y trouve à ce dessin
}

/// Au dessin d'une bobine, dans box : l'angle de ses rayons [degrés], si c'est elle qui tourne
inline std::optional<int> turn_angle(Rect16 box) {
    detail::Turn &t = detail::engine.turn;
    if (!t.way || t.owner.who != detail::engine.drawing.who || !t.card.Contain(box)) {
        return std::nullopt;
    }
    const int edge = box.Width() / 11; // hors des rayons, rien ne change
    t.spool = Rect16(int16_t(box.Left() + edge), int16_t(box.Top() + edge), uint16_t(box.Width() - 2 * edge), uint16_t(box.Height() - 2 * edge));
    return t.step * 120 / turn_steps;
}

/// Tout à sa place finale au prochain dessin : un nouveau contact, un réglage, une image en retard. Une bobine continue
inline void finish() {
    for (detail::Move &m : detail::engine.moves) {
        if (m.left) {
            detail::go(m, 256);
        }
    }
}

/// À chaque tour de l'interface, hors d'un dessin. Vrai : une image est due (à dessiner tout de suite)
inline bool step(uint32_t now) {
    detail::Engine &e = detail::engine;
    bool drew = false;
    if (detail::Turn &t = e.turn; e.on && t.way && !t.spool.IsEmpty() && now - t.last >= turn_ms) {
        t.last = now;
        t.step = uint8_t((t.step + turn_steps + t.way) % turn_steps);
        detail::mark(t.owner, t.spool);
        drew = true;
    }
    const uint32_t gap = now - e.last;
    if (gap < frame_ms) {
        return drew;
    }
    e.last = now;
    if (gap > late_ms && std::ranges::any_of(e.moves, [](const detail::Move &m) { return m.left && !m.armed; })) {
        finish();
        return true;
    }
    for (detail::Move &m : e.moves) {
        if (!m.left) {
            continue;
        }
        if (m.armed) { // dessinée une première fois : son temps commence ici
            m.armed = false;
            m.start = now - 2 * frame_ms;
        }
        detail::go(m, int(std::min<uint32_t>((now - m.start) * 256 / m.ms, 256)));
        drew = true;
    }
    return drew;
}

/// Permettre ou couper : coupées, tout est à sa place finale
inline void allow(bool on) {
    if (detail::engine.on && !on) {
        finish();
    }
    detail::engine.on = on;
}

inline bool on() {
    return detail::engine.on;
}

/// Il reste une image à dessiner
inline bool busy() {
    const detail::Engine &e = detail::engine;
    return e.turn.way || std::ranges::any_of(e.moves, [](const detail::Move &m) { return m.left != 0; });
}

/// who va être détruit. Vrai : il laisse un mouvement au milieu à l'écran
inline bool forget(const void *who) {
    detail::Engine &e = detail::engine;
    bool middle = false;
    for (detail::Move &m : e.moves) {
        if (m.owner.who == who) {
            middle = middle || m.left;
            if (m.what == What::marker) {
                m.owner = {}; // l'écran suivant le reprend où il en est
            } else {
                m = {};
            }
        }
    }
    if (e.turn.owner.who == who) {
        e.turn = {};
    }
    return middle;
}

/// Une feuille monte du bas de l'écran : le même dessin que ui::render, tranche par tranche, de bas en haut (autant
/// d'octets, un seul Frame). Rend les octets du Frame, comme ui::render
inline size_t rise(Rect16 rect, ui::Paint paint, const void *model, ui::Sink out) {
    if (!on()) {
        return ui::render(rect, paint, model, out);
    }
    static ui::Sink screen;
    screen = out;
    return ui::render(rect, paint, model, [](Rect16 r, ui::BandFill fill, const void *ctx) {
        constexpr int slice = 24; // lignes : moins, chaque tranche attend la fin de son envoi sans rien calculer en face
        for (int bottom = r.Bottom() + 1; bottom > r.Top(); bottom -= slice) {
            const int top = std::max<int>(bottom - slice, r.Top());
            screen(Rect16(r.Left(), int16_t(top), r.Width(), uint16_t(bottom - top)), fill, ctx);
        }
    });
}

// ---- Liaison avec l'imprimante (motion_od3d.cpp) ----

/// gui_loop, avant le dessin : relit ce qui permet les animations et avance l'horloge. Vrai : dessiner tout de suite
bool gui_step();

/// Le filament de la phase (PhasesLoadUnload) d'une opération avance (+1), recule (-1) ou ne bouge pas (0)
int spool_way(uint16_t phase);

} // namespace od3d::motion
