/// @file
/// OneDrop3D (17/12) : la barre LED (led_bar_math_od3d.hpp) — couleurs visibles, avance d'un changement d'outil, priorité
/// des signaux de Prusa.
#include <catch2/catch_test_macros.hpp>
#include <feature/od3d/led_bar_math_od3d.hpp>
#include <gui/od3d/spool_draw.hpp>

#include <set>
#include <vector>

using namespace od3d::led_bar;
namespace tint = od3d::spool::tint;

namespace {

int brightest(Rgb c) {
    return std::max({ int(c >> 16 & 0xFF), int(c >> 8 & 0xFF), int(c & 0xFF) });
}

/// Luminosité des 3 LED, à leur plus fort sur une seconde
std::array<int, led_count> peak(const Scene &s) {
    std::array<int, led_count> out {};
    for (uint32_t ms = 0; ms < 3072; ms += 40) {
        const Bar bar = paint(s, 0xFFFFFF, ms);
        for (int i = 0; i < led_count; ++i) {
            out[i] = std::max(out[i], brightest(bar[i]));
        }
    }
    return out;
}

} // namespace

TEST_CASE("barre LED : toute bobine se voit, aucune ne se confond") {
    std::set<Rgb> seen;
    for (const Color c : { tint::black, tint::white, tint::grey, tint::red, tint::orange, tint::yellow, tint::green, tint::blue, tint::violet }) {
        const Rgb led = led_colour(c.raw);
        INFO(c.raw);
        CHECK(brightest(led) >= 0x50);
        CHECK(seen.insert(led).second);
        // Même en fond d'impression, la LED pas encore faite ne s'éteint pas tout à fait
        CHECK(brightest(paint({ .show = Show::printing, .fill = 0 }, led, 0)[2]) > 0);
    }
    // Noir : un blanc doux, moins fort que le gris et le blanc
    const Rgb black = led_colour(0x000000);
    CHECK((black >> 16 & 0xFF) == (black & 0xFF));
    CHECK(brightest(black) < brightest(led_colour(tint::grey.raw)));
    CHECK(brightest(led_colour(tint::grey.raw)) < brightest(led_colour(tint::white.raw)));
    // Une couleur est ravivée, sa teinte reste : le vert de nos bobines n'est pas un blanc verdâtre
    const Rgb green = led_colour(tint::green.raw);
    CHECK((green >> 8 & 0xFF) == 255);
    CHECK((green >> 16 & 0xFF) < 64);
    CHECK(led_colour(0x0000FF) == 0x0000FF);
    CHECK(led_colour(0x000060) == 0x0000FF); // bleu marine : bleu
}

TEST_CASE("bandeau du plateau : la voie blanche, pour un blanc ou un gris seulement") {
    for (const Color c : { tint::black, tint::white, tint::grey }) {
        const Rgb led = scale(led_colour(c.raw), print_level);
        CHECK(white_of(led) > 0);
        CHECK(white_of(led) == (led & 0xFF));
    }
    for (const Color c : { tint::red, tint::orange, tint::yellow, tint::green, tint::blue, tint::violet }) {
        CHECK(white_of(scale(led_colour(c.raw), print_level)) == 0);
    }
    for (int part = 0; part <= 255; ++part) {
        CHECK(white_of(scene_colour({ Show::heating, uint8_t(part) }, 0)) == 0); // la chauffe garde ses couleurs
    }
    CHECK(white_of(0) == 0);
}

TEST_CASE("barre LED : changement d'outil du MMU, étape par étape") {
    Path path;
    CHECK(path.feed(Move::hold, 0).show == Show::working); // le galet se serre : rien ne dit encore le sens
    CHECK(path.way() == Path::Way::unknown);

    // L'ancienne sort : de l'extrudeur au FINDA, puis à la poulie
    CHECK(path.feed(Move::to_finda_back, 12) == Scene { Show::filament, one_led, true });
    CHECK(path.way() == Path::Way::out);
    CHECK(path.feed(Move::to_pulley_back, 25) == Scene { Show::filament, 0, true });
    CHECK(path.feed(Move::hold, 25) == Scene { Show::filament, 0, false }); // le sélecteur bouge : barre vide

    // La nouvelle entre : une LED par étape finie, jamais en arrière
    uint8_t last = 0;
    for (const Move m : { Move::to_finda, Move::to_gears, Move::to_sensor }) {
        const Scene s = path.feed(m, 50);
        CHECK(path.way() == Path::Way::in);
        CHECK(s.step);
        CHECK(s.fill >= last);
        last = s.fill;
    }
    CHECK(last == 2 * one_led);
    CHECK(path.feed(Move::hold, 75).fill == last); // rien n'avance : la barre non plus
    // Vers la buse, mesuré
    CHECK(path.feed(Move::to_nozzle, 0).fill == last);
    CHECK(path.feed(Move::to_nozzle, 50).fill > last);
    CHECK(path.feed(Move::to_nozzle, 100).fill == 255);
    CHECK(path.feed(Move::purge, 100).show == Show::purging);
}

TEST_CASE("barre LED : déchargement, pointe façonnée puis retrait") {
    Path path;
    CHECK(path.feed(Move::heat, 10).show == Show::heating);
    CHECK(path.feed(Move::ram, 0).fill == 255);
    CHECK(path.feed(Move::ram, 100).fill == 2 * one_led);
    CHECK(path.feed(Move::to_finda_back, 0).fill == one_led);
    CHECK(path.feed(Move::to_pulley_back, 0).fill == 0);
}

TEST_CASE("barre LED : préchargement, le petit recul du MMU n'est pas un déchargement") {
    Path path;
    path.feed(Move::to_finda, 25);
    CHECK(path.feed(Move::to_pulley_back, 50) == Scene { Show::filament, 0, false });
    CHECK(path.way() == Path::Way::in);
}

TEST_CASE("barre LED : sans MMU, l'avancement de Prusa, sans la part de la chauffe") {
    Path path;
    path.feed(Move::heat, 40);
    CHECK(path.feed(Move::in, 60).fill == 0);
    CHECK(path.feed(Move::in, 80).fill == 127);
    CHECK(path.feed(Move::in, 100).fill == 255);

    Path out;
    CHECK(out.feed(Move::out, 50).fill == 255);
    CHECK(out.feed(Move::out, 100).fill == 0);
    CHECK(out.feed(Move::out, 30).fill == 255); // un avancement qui recule ne déborde pas
}

TEST_CASE("barre LED : part d'une étape dans la commande du MMU") {
    CHECK(step_percent(25, 1, 4) == 0); // pointe façonnée : 2e de 4
    CHECK(step_percent(37, 1, 4) == 48);
    CHECK(step_percent(50, 1, 4) == 100);
    CHECK(step_percent(83, 5, 6) == 0); // vers la buse : 6e de 6
    CHECK(step_percent(100, 5, 6) == 100);
    CHECK(step_percent(75, 5, 6) == 0); // Prusa n'avance plus dans cette commande : la barre non plus
}

TEST_CASE("barre LED : un signal de Prusa passe avant tout") {
    Facts f { .signal = true, .busy = true, .op = { Show::filament, 100, true }, .heating = true, .heat = 10, .printing = true, .percent = 50 };
    CHECK(choose(f) == Scene {});
    f.signal = false;
    CHECK(choose(f) == f.op);
    f.op = { .show = Show::heating }; // la chauffe d'un chargement
    CHECK(choose(f) == Scene { Show::heating, 10 });
    f.busy = false;
    CHECK(choose(f) == Scene { Show::heating, 10 });
    f.heating = false;
    CHECK(choose(f) == Scene { Show::printing, 127 });
    f.printing = false;
    CHECK(choose(f) == Scene {}); // au repos, terminée : la couleur du thème, le vert de Prusa
}

TEST_CASE("barre LED : la chauffe") {
    CHECK(heats(false, 25, 215));
    CHECK_FALSE(heats(false, 205, 215)); // la régulation, ou un filament un peu plus froid
    CHECK(heats(true, 205, 215));
    CHECK_FALSE(heats(true, 212, 215));
    CHECK_FALSE(heats(true, 100, 0)); // refroidit
    CHECK(heat_part(25, 215) == 0);
    CHECK(heat_part(10, 215) == 0);
    CHECK(heat_part(120, 215) == 127);
    CHECK(heat_part(215, 215) == 255);
    CHECK(heat_part(20, 0) == 255);
    CHECK(scene_colour({ Show::heating, 0 }, 0) == heat_cold);
    CHECK(scene_colour({ Show::heating, 255 }, 0) == heat_hot);
}

TEST_CASE("barre LED : ce que montrent les 3 LED") {
    // Étape en cours : la LED finie pleine, la suivante respire, la dernière éteinte
    const std::array<int, led_count> gears = peak({ Show::filament, one_led, true });
    CHECK(gears[0] == 255);
    CHECK((gears[1] > 150 && gears[1] < 255));
    CHECK(gears[2] == 0);
    // Mesuré : la luminosité de la LED en cours dit la part
    const Bar half = paint({ Show::filament, 127, false }, 0xFFFFFF, 0);
    CHECK(brightest(half[0]) == 255);
    CHECK((brightest(half[1]) > 100 && brightest(half[1]) < 155));
    CHECK(brightest(half[2]) == 0);
    // Seul un signal de Prusa éteint toute la barre : jamais nous, à aucun instant, dès qu'un filament est là
    for (const Scene s : { Scene { Show::heating, 0 }, Scene { Show::filament, 0, true }, Scene { Show::purging, 255 }, Scene { Show::working, 0 }, Scene { Show::printing, 0 } }) {
        for (uint32_t ms = 0; ms < 3072; ms += 40) {
            const Bar bar = paint(s, led_colour(0xFF0000), ms);
            CHECK(std::max({ brightest(bar[0]), brightest(bar[1]), brightest(bar[2]) }) > 0);
        }
    }
    // Discrète pendant l'impression, et immobile (rien à renvoyer aux LED)
    CHECK(peak({ Show::printing, 255 })[0] == print_level);
    CHECK(paint({ Show::printing, 100 }, 0x00FF00, 0) == paint({ Show::printing, 100 }, 0x00FF00, 777));
}

TEST_CASE("barre LED : aucune LED ne saute, et l'image finit par arriver") {
    Bar shown { 0xFF0000, 0x000000, 0x102030 };
    const Bar target { 0x00FF10, 0xFFFFFF, 0x102031 };
    int images = 0;
    while (shown != target && images < 100) {
        const Bar next = ease(shown, target);
        CHECK(next != shown);
        shown = next;
        ++images;
    }
    CHECK(images < 15); // ~0,5 s
}

TEST_CASE("led bar: from our scene to a Prusa signal, its hidden colour never shows") {
    // Porte ouverte pendant une impression : Prusa fond du bleu (caché) vers le jaune en 400 ms ; la barre était orange
    constexpr Rgb orange = 0x502000, blue = 0x0000FF, yellow = 0xFFFF00;
    Bar shown { orange, orange, orange };
    for (uint32_t ms = 40; ms <= 1200; ms += 40) {
        const Rgb prusa = ms < prusa_fade_ms ? mix(blue, yellow, uint8_t(ms * 255 / prusa_fade_ms)) : yellow;
        shown = leave(shown, { prusa, prusa, prusa }, ms);
        CHECK((shown[0] & 0xFF) == 0); // jamais de bleu
    }
    CHECK(shown == Bar { yellow, yellow, yellow });
    CHECK(leave({ orange, orange, orange }, { blue, yellow, 0 }, 5000) == Bar { blue, yellow, 0 }); // sinon, Prusa tel quel
}
