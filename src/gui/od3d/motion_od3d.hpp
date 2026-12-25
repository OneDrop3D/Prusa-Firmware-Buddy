/// @file
/// OneDrop3D (25/12) : les animations de l'interface, en un seul endroit : une horloge, une courbe (départ vif, arrivée
/// douce), trois durées, un nombre fixe de mouvements, aucune allocation. Mode d'emploi : doc/od3d/STYLE.md §6 ter.
///
/// Deux familles :
/// - follow() : un composant dit la valeur à montrer (interrupteur, barre, anneau, chiffre, coche, repère d'onglet) et
///   reçoit celle de l'instant. Il ne garde rien : la valeur montrée est ici, par propriétaire et par rectangle. Rien ne
///   change pendant un dessin (toutes ses bandes voient le même instant) ; entre deux dessins, step() avance l'horloge et ne
///   marque que les points qui bougent ;
/// - fade() : la lumière d'une cible quittée (doigt levé, molette partie) s'en va une ligne sur quatre à la fois. Chaque
///   ligne envoyée est une ligne du dessin final : autant d'octets que sans animation, et rien à mélanger.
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
inline constexpr uint8_t comb = 4; ///< la lumière s'en va une ligne sur comb à la fois
inline constexpr size_t max_moves = 16, max_fades = 4;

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
};

/// Un mouvement à l'instant du dessin
struct Shown {
    int from, to;
    int t; ///< 0 à 256 ; 256 : arrivé

    constexpr bool moving() const { return t < 256; }
    constexpr int at(int time) const { return from + (to - from) * ease(std::clamp(time, 0, 256)) / 256; }
    constexpr int now() const { return at(t); }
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

    struct Fade {
        Owner owner;
        Rect16 rect;
        uint32_t start = 0;
        uint8_t sent = 0, due = 0; ///< quarts de lignes envoyés, à envoyer ; due 0 : place libre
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
        std::array<Fade, max_fades> fades;
        Turn turn;
        Owner drawing; ///< le dessin en cours
        uint32_t last = 0; ///< dernière image
        bool whole = false; ///< le dessin en cours est entier
        bool crowded = false; ///< une valeur a été oubliée faute de place : une coche neuve n'est plus sûre d'être neuve
        bool on = false; ///< les animations sont permises
        bool owed = false; ///< finish() a coupé une lumière au milieu : ses dernières lignes restent à envoyer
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
        case What::toggle:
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
            for (detail::Fade &f : detail::engine.fades) {
                if (f.owner.who == owner.who) {
                    f = {}; // ses lignes effaceraient une valeur peinte à part (liste)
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

/// La lumière quitte r, que le modèle montre déjà éteint : send_fades l'enverra en quatre fois. Faux : à redessiner tout
/// de suite (pas d'animation, ou plus de place)
inline bool fade(Owner owner, Rect16 r) {
    detail::Engine &e = detail::engine;
    if (!e.on || r.IsEmpty()) {
        return false;
    }
    auto f = std::ranges::find_if(e.fades, [&](const detail::Fade &k) { return k.due && k.owner.who == owner.who && k.rect == r; });
    if (f == e.fades.end()) {
        f = std::ranges::find(e.fades, 0, &detail::Fade::due);
    }
    if (f == e.fades.end()) {
        return false;
    }
    *f = { .owner = owner, .rect = r, .start = e.last, .sent = 0, .due = 1 };
    return true;
}

/// Dans le dessin de who : les lignes dues, par send(rect, sink), qui rend rect d'un flux par sink. Ce qui coupe keep_out
/// (un dialogue ouvert) attend
template <class Send>
void send_fades(const void *who, Rect16 keep_out, ui::Sink out, Send &&send) {
    static uint8_t from, to;
    static ui::Sink screen;
    for (detail::Fade &f : detail::engine.fades) {
        if (f.owner.who != who || f.sent >= f.due || f.rect.HasIntersection(keep_out)) {
            continue;
        }
        from = f.sent;
        to = f.sent = f.due;
        screen = out;
        send(f.rect, from == 0 && to == comb ? out : ui::Sink([](Rect16 r, ui::BandFill fill, const void *ctx) {
            static constexpr uint8_t order[comb] = { 0, 2, 1, 3 }; // une ligne sur deux dès le deuxième envoi
            for (uint8_t k = from; k < to; ++k) {
                for (int y = r.Top() + order[k]; y <= r.Bottom(); y += comb) {
                    screen(Rect16(r.Left(), int16_t(y), r.Width(), 1), fill, ctx);
                }
            }
        }));
        if (f.sent == comb) {
            f = {};
        }
    }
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
    for (detail::Fade &f : detail::engine.fades) {
        if (f.due) {
            detail::engine.owed = detail::engine.owed || f.due < comb;
            f.due = comb;
        }
    }
}

/// À chaque tour de l'interface, hors d'un dessin. Vrai : une image est due (à dessiner tout de suite)
inline bool step(uint32_t now) {
    detail::Engine &e = detail::engine;
    bool drew = std::exchange(e.owed, false);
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
    for (detail::Fade &f : e.fades) {
        if (!f.due || f.due == comb) {
            continue;
        }
        if (const uint8_t due = uint8_t(1 + std::min<uint32_t>((now - f.start) * (comb - 1) / quick, comb - 1)); due != f.due) {
            f.due = due;
            drew = true;
        }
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
    return e.turn.way || std::ranges::any_of(e.moves, [](const detail::Move &m) { return m.left != 0; })
        || std::ranges::any_of(e.fades, [](const detail::Fade &f) { return f.due && f.due < comb; });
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
    for (detail::Fade &f : e.fades) {
        if (f.owner.who == who) {
            f = {};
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
