/// @file
/// OneDrop3D (retour du 17/12) : ce que montre la barre LED sous l'écran, partie pure, testée dans
/// tests/unit/feature/od3d/led_bar_test.cpp. Lecture de l'imprimante et réglage : gui/od3d/led_bar_od3d.hpp.
///
/// Le firmware ne commande que 3 LED de la barre (la 4e adresse de la chaîne est le rétroéclairage de l'écran), même si on
/// en voit plus : certaines sont reliées ensemble. Entre deux LED, l'avancement se lit à la luminosité de la suivante.
///
/// - Un filament qui avance ou recule : la barre se remplit ou se vide, de sa couleur. Le MMU ne dit que ses étapes (FINDA,
///   roues de l'extrudeur, capteur) : une LED par étape finie, et celle de l'étape en cours respire. Là où l'avance est
///   mesurée (vers la buse, pointe façonnée, chargement sans MMU), elle suit la mesure.
/// - Chauffe : du bleu au rose selon l'écart à la température. Impression : l'avancement, discret, de la couleur de la bobine.
/// - Un signal de Prusa (pause, avertissement, erreur, coupure) passe avant tout. Lui seul fait clignoter toute la barre :
///   un filament orange ou rouge ne peut pas passer pour lui.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace od3d::led_bar {

using Rgb = uint32_t; ///< 0xRRGGBB
inline constexpr uint8_t led_count = 3;
using Bar = std::array<Rgb, led_count>;

inline constexpr uint8_t one_led = 255 / led_count; ///< part du remplissage (0 à 255) d'une LED

constexpr Rgb each_channel(Rgb a, Rgb b, auto f) {
    return Rgb(f(int(a >> 16 & 0xFF), int(b >> 16 & 0xFF))) << 16 | Rgb(f(int(a >> 8 & 0xFF), int(b >> 8 & 0xFF))) << 8 | Rgb(f(int(a & 0xFF), int(b & 0xFF)));
}

constexpr Rgb scale(Rgb c, uint8_t level) {
    return each_channel(c, 0, [level](int v, int) { return v * level / 255; });
}

/// De a vers b, t de 0 à 255
constexpr Rgb mix(Rgb a, Rgb b, uint8_t t) {
    return each_channel(a, b, [t](int x, int y) { return x + (y - x) * t / 255; });
}

/// La couleur d'une bobine sur une LED. Une LED n'a ni noir ni pastel : les couleurs sont ravivées (sinon elles virent au
/// blanc), un gris reste un blanc plus ou moins fort, et une bobine noire est un blanc doux
constexpr Rgb led_colour(Rgb c) {
    const int r = c >> 16 & 0xFF, g = c >> 8 & 0xFF, b = c & 0xFF;
    const int hi = std::max({ r, g, b }), lo = std::min({ r, g, b });
    constexpr int dark = 0x50;
    if ((hi - lo) * 4 < hi || hi < 0x18) { // noir, gris, blanc
        const int level = hi < dark ? dark : std::max(hi * hi / 255, dark + 24);
        return Rgb(level << 16 | level << 8 | level);
    }
    const int level = hi < dark ? 160 : 255;
    const auto vivid = [&](int v) { return Rgb(v * v * level / (hi * hi)); };
    return vivid(r) << 16 | vivid(g) << 8 | vivid(b);
}

/// La voie blanche du bandeau sous le plateau, pour un blanc ou un gris seulement (retour du 20/12 : fait de rouge, vert et
/// bleu, il tire sur le rose). En plus des trois autres : rien ne confirme que le bandeau a des LED blanches
constexpr uint8_t white_of(Rgb c) {
    const Rgb v = c & 0xFF;
    return c == v * 0x010101 ? uint8_t(v) : 0;
}

enum class Show : uint8_t {
    none, ///< rien de nous : ce que montre Prusa
    heating,
    filament, ///< le filament avance ou recule
    purging, ///< il coule : une vague sur la barre pleine
    working, ///< une opération sans position connue : une lumière qui court
    printing,
};

struct Scene {
    Show show = Show::none;
    uint8_t fill = 0; ///< part de la barre, 0 à 255
    bool step = false; ///< une étape est en cours après elle : la LED suivante respire

    constexpr bool operator==(const Scene &) const = default;
};

/// Ce que fait le filament dans une étape de Prusa
enum class Move : uint8_t {
    hold, ///< rien : le sélecteur, le galet, un déplacement de la tête
    heat,
    purge,
    // Le MMU : des étapes
    ram, ///< la pointe est façonnée, mesuré
    to_finda_back, ///< de l'extrudeur au FINDA
    to_pulley_back, ///< du FINDA à la poulie
    to_finda,
    to_gears, ///< du FINDA aux roues de l'extrudeur
    to_sensor, ///< des roues au capteur
    to_nozzle, ///< du capteur à la buse, mesuré
    // Sans MMU : l'avancement de toute l'opération
    out,
    in,
};

/// Avancement (0 à 100) de l'étape index d'une commande du MMU qui en a count : Prusa publie celui de la commande, chaque
/// étape y prend la même part (mmu2_progress.cpp)
constexpr uint8_t step_percent(uint8_t progress, uint8_t index, uint8_t count) {
    return uint8_t(std::clamp(progress * count - index * 100, 0, 100));
}

/// Où en est le filament pendant une opération ; remis à neuf au début de chacune
class Path {
public:
    enum class Way : uint8_t { unknown, in, out };

    /// percent : de l'étape (ram, to_nozzle) ou de l'opération (out, in)
    constexpr Scene feed(Move move, uint8_t percent) {
        percent = std::min<uint8_t>(percent, 100);
        const uint8_t part = uint8_t(percent * one_led / 100);
        step = true;
        switch (move) {
        case Move::heat:
            return { .show = Show::heating };
        case Move::purge:
            way_ = Way::in;
            fill = 255;
            return { .show = Show::purging, .fill = fill };
        case Move::ram:
            at(Way::out, uint8_t(255 - part));
            break;
        case Move::to_finda_back:
            at(Way::out, one_led);
            break;
        case Move::to_pulley_back:
            if (way_ == Way::in) {
                step = false; // préchargement : il a vu le FINDA et revient d'un rien
                break;
            }
            at(Way::out, 0);
            break;
        case Move::to_finda:
            at(Way::in, 0);
            break;
        case Move::to_gears:
            at(Way::in, one_led);
            break;
        case Move::to_sensor:
            at(Way::in, 2 * one_led);
            break;
        case Move::to_nozzle:
            at(Way::in, uint8_t(2 * one_led + part));
            break;
        case Move::out:
        case Move::in: {
            const Way way = move == Move::in ? Way::in : Way::out;
            if (way_ != way) {
                base = percent; // ce qui précède (la chauffe) n'est pas une avance
            }
            const int done = std::max(percent - base, 0) * 255 / std::max(100 - base, 1);
            at(way, uint8_t(move == Move::in ? done : 255 - done));
            step = false;
            break;
        }
        case Move::hold:
            step = false;
            break;
        }
        return way_ == Way::unknown ? Scene { .show = Show::working } : Scene { .show = Show::filament, .fill = fill, .step = step };
    }

    /// Quelle bobine : celle qui sort, ou celle qui entre
    constexpr Way way() const { return way_; }

private:
    constexpr void at(Way way, uint8_t position) {
        way_ = way;
        fill = position;
    }

    Way way_ = Way::unknown;
    uint8_t fill = 0;
    uint8_t base = 0;
    bool step = false;
};

/// Une chauffe est en cours : au-delà de 15 °C d'écart, jusqu'à 3 °C (pas pour les écarts de la régulation)
constexpr bool heats(bool was, int now, int target) {
    return target > 0 && target - now > (was ? 3 : 15);
}

/// Part faite d'une chauffe, depuis la température d'une pièce
constexpr uint8_t heat_part(int now, int target) {
    constexpr int room = 25;
    return target <= room ? 255 : uint8_t(std::clamp((now - room) * 255 / (target - room), 0, 255));
}

struct Facts {
    bool signal = false; ///< pause, avertissement, erreur, coupure : à Prusa
    bool busy = false; ///< une opération du filament, qui n'attend personne
    Scene op {}; ///< Path::feed
    bool heating = false;
    uint8_t heat = 255; ///< heat_part de ce qui est le plus loin
    bool printing = false;
    uint8_t percent = 0;
};

constexpr Scene choose(const Facts &f) {
    if (f.signal) {
        return {};
    }
    if (f.busy && f.op.show != Show::heating) {
        return f.op;
    }
    if (f.busy || f.heating) {
        return { .show = Show::heating, .fill = f.heat };
    }
    if (f.printing) {
        return { .show = Show::printing, .fill = uint8_t(std::min<uint8_t>(f.percent, 100) * 255 / 100) };
    }
    return {};
}

inline constexpr Rgb heat_cold = 0x0050FF, heat_hot = 0xFF0060; ///< ni l'orange ni le rouge franc des signaux
inline constexpr uint8_t print_level = 80, print_rest = 14; ///< discret : partie faite, reste

/// La couleur de toute la scène (aussi celle du bandeau sous le plateau, qui n'en a qu'une) ; filament : led_colour()
constexpr Rgb scene_colour(const Scene &s, Rgb filament) {
    return s.show == Show::heating ? mix(heat_cold, heat_hot, s.fill) : filament;
}

/// La scène à l'instant ms. Des entiers : à chaque image (25 par seconde), dans la tâche de l'écran
constexpr Bar paint(const Scene &s, Rgb filament, uint32_t ms) {
    const Rgb colour = scene_colour(s, filament);
    const int t = ms % 1024;
    const int breath = t < 512 ? t / 2 : (1023 - t) / 2; // 0 → 255 → 0 en une seconde
    Bar bar {};
    for (int i = 0; i < led_count; ++i) {
        const int lit = std::clamp(s.fill - i * one_led, 0, int(one_led)) * 255 / one_led;
        // Une lumière qui court de gauche à droite : elle passe à pleine force puis s'éteint en un quart de seconde
        const int since = int((ms + (led_count - i) * 256) % (led_count * 256));
        const int comet = since < 256 ? 255 - since : 0;
        int level = 0;
        switch (s.show) {
        case Show::none:
            break;
        case Show::filament:
            level = s.step && i == s.fill / one_led ? std::max(lit, 20 + breath * 180 / 255) : lit;
            break;
        case Show::purging:
            level = 100 + comet * 155 / 255;
            break;
        case Show::working:
            level = 10 + comet * 190 / 255;
            break;
        case Show::heating:
            level = 24 + lit * 231 / 255;
            break;
        case Show::printing:
            level = print_rest + lit * (print_level - print_rest) / 255;
            break;
        }
        bar[i] = scale(colour, uint8_t(level));
    }
    return bar;
}

/// Une image vers la suivante : un tiers du chemin, pour qu'aucune LED ne saute (une étape se fond en ~0,3 s)
constexpr Bar ease(const Bar &from, const Bar &to) {
    Bar bar {};
    for (int i = 0; i < led_count; ++i) {
        bar[i] = each_channel(from[i], to[i], [](int a, int b) { return b - a < 3 && a - b < 3 ? b : a + (b - a) / 3; });
    }
    return bar;
}

inline constexpr uint32_t prusa_fade_ms = 400; ///< fondu de Prusa d'un état à l'autre (AnimationController)

/// Retour du 18/12 (« la barre clignote de 2 à 4 couleurs » au réveil) : de notre dernière scène vers un état de Prusa, since_ms
/// après elle. Prusa fond depuis SA couleur d'avant, cachée par la nôtre (le bleu de l'impression) : pendant ce fondu, la
/// barre s'éteint ; puis elle rejoint Prusa
constexpr Bar leave(const Bar &shown, const Bar &prusa, uint32_t since_ms) {
    return since_ms < prusa_fade_ms ? ease(shown, Bar {}) : since_ms < 2 * prusa_fade_ms ? ease(shown, prusa) : prusa;
}

} // namespace od3d::led_bar
