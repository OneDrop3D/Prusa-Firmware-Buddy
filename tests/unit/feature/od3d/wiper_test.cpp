// OneDrop3D (T226) : essuyeur de buse : place relevée, droit de nettoyer pendant l'impression, moment du nettoyage
#include <feature/od3d/wiper_math_od3d.hpp>
#include <feature/od3d/wiper_presets_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::wiper;

namespace {
Saved pad() {
    Saved s = with_preset({}, Kind::silicone);
    s.ax = to_saved(200), s.ay = to_saved(-15), s.bx = to_saved(170), s.by = to_saved(-12);
    s.z = to_saved(1.25f);
    s.known = Saved::corner_a | Saved::corner_b | Saved::height;
    return s;
}
// Brosse de Prusa, CORE One : où va la buse en Y ; Z_CEILING_CLEARANCE
Refusal on_brush(const Printed &p, float top, bool large = false) {
    return check(Mount::bed, -16.5f, -13.5f, lowest_mm, p, top, 100, large);
}
Printed block(float y0, float y1, float top) {
    Printed p;
    for (float z = 1.2f; z <= top; z += 0.2f) {
        p.grow(y0, z);
        p.grow(y1, z);
    }
    return p;
}
} // namespace

TEST_CASE("wiper: place relevée") {
    Saved s = pad();
    CHECK(placed(s));
    CHECK(rect(s).x0 == 170.f); // coins dans n'importe quel ordre
    CHECK(along_x(rect(s)));
    s.known = Saved::corner_a | Saved::corner_b; // pas de hauteur : il en faut une au plateau, pas au châssis
    CHECK_FALSE(placed(s));
    s.mount = Mount::frame;
    CHECK(placed(s));
    s.bx = s.ax;
    s.by = s.ay; // deux fois le même coin
    CHECK_FALSE(placed(s));
    s = pad();
    s.z = to_saved(-2); // plus bas que le plateau
    CHECK_FALSE(placed(s));
    s = pad();
    s.bx = to_saved(50); // 150 mm : coin mal relevé
    CHECK_FALSE(placed(s));
    CHECK_FALSE(placed({}));
    CHECK(placed(with_preset({}, Kind::prusa)));
    CHECK(mm(to_saved(-18.27f)) == -18.27f);
}

TEST_CASE("wiper: rangées") {
    Saved s = pad();
    CHECK(add_row(s, { 180, -14 }));
    CHECK(mm(s.row[0]) == -14.f); // en travers de la longueur
    CHECK_FALSE(add_row(s, { 180, -5 })); // hors des coins
    CHECK(add_row(s, { 180, -13 }));
    CHECK(add_row(s, { 180, -12 }));
    CHECK(add_row(s, { 180, -15 }));
    CHECK_FALSE(add_row(s, { 180, -14 })); // pleine
    CHECK(s.rows == max_rows);
    Saved none = with_preset({}, Kind::brush);
    CHECK_FALSE(add_row(none, { 0, 0 })); // les coins d'abord
}

TEST_CASE("wiper: la pièce remontée passe-t-elle ?") {
    // FAMILLE, tour comprise : Y lu dans son G-code, par tranches de 10 mm
    constexpr float y0[] = { 79.6f, 78.3f, 79.5f, 79.9f, 81.2f, 82.5f, 82.6f, 87.2f, 87.8f, 88.6f };
    const auto famille = [&](float top) {
        Printed p;
        for (int i = 0; i * 10 < top; ++i) {
            p.grow(y0[i], i * 10 + 5);
            p.grow(180, i * 10 + 5);
        }
        return p;
    };
    CHECK(on_brush(famille(30), 30) == Refusal::none); // couches 150, 300 et 450
    CHECK(on_brush(famille(60), 60) == Refusal::none);
    CHECK(on_brush(famille(90), 90) == Refusal::none);
    CHECK(on_brush(famille(100), 120) == Refusal::ceiling); // couche 600

    CHECK(on_brush(block(40, 180, 30), 30) == Refusal::print_near);
    CHECK(on_brush(block(50, 180, 5), 5) == Refusal::none); // basse : sous la tête, seul le conduit d'air compte
    CHECK(on_brush(block(80, 180, 90), 90) == Refusal::print_near);
    CHECK(on_brush(block(80, 180, 30), 30, true) == Refusal::print_near); // CORE One L : contour plus large
    CHECK(on_brush({}, 30) == Refusal::print_near); // place inconnue
    CHECK(on_brush({}, 0.6f) == Refusal::none); // ligne de purge seulement
    CHECK(on_brush({}, 0) == Refusal::none); // plateau vide
    Printed resumed = block(120, 180, 30);
    resumed.unknown = true;
    CHECK(on_brush(resumed, 30) == Refusal::print_near);
    // Essuyeur derrière la pièce : le devant de la tête est court
    CHECK(check(Mount::bed, 215, 218, 0, block(50, 180, 60), 60, 100, false) == Refusal::none);
    CHECK(check(Mount::bed, 215, 218, 0, block(50, 200, 60), 60, 100, false) == Refusal::print_near);
    CHECK(check(Mount::frame, -16, -13, 0, block(0, 220, 200), 200, 100, false) == Refusal::none); // rien ne remonte
    // La portée ne baisse jamais avec la hauteur
    for (float h = 1; h < 110; ++h) {
        CHECK(reach_behind(h + 1, false) >= reach_behind(h, false));
    }
    CHECK(reach_behind(30, false) == 68.3f);
    CHECK(reach_behind(31, false) == 76.f);
}

TEST_CASE("wiper: toutes les N couches, sur un trajet rétracté") {
    Trigger t;
    float e = 0;
    int cleanings = 0, at = 0;
    const auto go = [&](float x0, float x1, float z, float de) {
        const bool now = t.move(x0, 100, e, x1, 100, z, e + de, 3);
        e += de;
        return now;
    };
    for (int layer = 1; layer <= 10; ++layer) {
        const float z = layer * 0.2f;
        CHECK_FALSE(go(0, 50, z, 2)); // tracé
        CHECK_FALSE(go(50, 60, z, 0)); // trajet sans rétraction : pas ici
        CHECK_FALSE(go(60, 60, z, -0.7f)); // rétraction
        if (go(60, 0, z, 0)) { // trajet rétracté
            ++cleanings;
            at = layer;
        }
        CHECK_FALSE(go(0, 0, z, 0.7f));
    }
    CHECK(cleanings == 3); // après les couches 3, 6 et 9
    CHECK(at == 10);
    CHECK(t.printed().bands[0].y0 == 100.f);
    CHECK(t.layer() == 10);
}

TEST_CASE("wiper: jamais pendant un changement de bobine") {
    Trigger t;
    t.move(0, 0, 0, 10, 0, 0.2f, 1, 1);
    t.move(10, 0, 1, 20, 0, 0.4f, 2, 1); // couche 2 : dû
    float e = 2;
    const auto go = [&](float x0, float x1, float de) {
        const bool now = t.move(x0, 0, e, x1, 0, 0.4f, e + de, 1);
        e += de;
        return now;
    };
    CHECK_FALSE(go(0, 0, -15)); // ramming fini, retrait
    CHECK_FALSE(go(0, 0, -40));
    CHECK_FALSE(go(0, 58, 20)); // refroidissement
    CHECK_FALSE(go(58, 0, -20));
    CHECK_FALSE(go(0, 5, 0)); // filament reculé de 55 mm : ce trajet n'est pas sûr
    CHECK_FALSE(go(5, 5, 4)); // chargement
    CHECK_FALSE(go(5, 60, 14));
    e = 0; // G92 E0 à la fin de la tour
    CHECK_FALSE(go(60, 70, 0)); // pas rétracté
    CHECK_FALSE(go(70, 70, -0.7f));
    CHECK(go(70, 0, 0));
    CHECK_FALSE(go(0, 5, 0)); // une fois
}

TEST_CASE("wiper: coupé, rien n'est dû mais la place est suivie") {
    Trigger t;
    for (int i = 1; i < 60; ++i) {
        CHECK_FALSE(t.move(0, 0, i - 1, 10, 5, i * 0.2f, i, 0));
    }
    CHECK(t.printed().bands[0].y1 == 5.f);
    CHECK(t.printed().bands[1].y1 == 5.f);
    t.move(0, 0, 59, 10, 0, 12, 60, 0, 30); // un arc peut dépasser ses bouts
    CHECK(t.printed().bands[1].y1 == 30.f);
    t.move(0, -30, 60, 10, -30, 12, 60, 0); // un trajet ne compte pas
    CHECK(t.printed().bands[1].y0 == -30.f); // (l'arc)
    Trigger low;
    low.move(200, -2, 0, 250, -2, 0.2f, 5, 0); // ligne de purge
    CHECK(low.printed().bands[0].y1 < low.printed().bands[0].y0);
}

namespace {
/// Une couche à la hauteur z : un tracé, puis un trajet rétracté. Vrai : nettoyer après ce trajet
bool layer(Trigger &t, float &e, float z, uint16_t every) {
    (void)t.move(10, 10, e, 20, 10, z, e + 1, every);
    e += 1;
    (void)t.move(20, 10, e, 20, 10, z, e - 0.8f, every); // rétraction
    const bool wipe = t.move(20, 10, e - 0.8f, 30, 30, z, e - 0.8f, every);
    (void)t.move(30, 30, e - 0.8f, 30, 30, z, e, every);
    return wipe;
}
} // namespace

TEST_CASE("wiper: objets l'un après l'autre, les couches du second comptent aussi (audit du 22/12, n° 12)") {
    Trigger t;
    float e = 0;
    int wipes[2] = {};
    for (int object = 0; object < 2; ++object) {
        for (int i = 1; i <= 100; ++i) {
            wipes[object] += layer(t, e, i * 0.2f, 20);
        }
    }
    CHECK(t.layer() == 200);
    CHECK(wipes[0] == 4); // couches 21, 41, 61, 81
    CHECK(wipes[1] == 5); // 101 (la 1re du second objet), puis toutes les 20
}

TEST_CASE("wiper: une tour de purge en retard ne fait pas compter les couches en double") {
    Trigger t;
    float e = 0;
    for (int i = 1; i <= 50; ++i) {
        (void)layer(t, e, i * 0.2f, 0);
    }
    for (int i = 1; i <= 10; ++i) { // la pièce à 10 mm et plus, la tour vers 5 mm
        (void)layer(t, e, 5 + i * 0.2f, 0);
        (void)layer(t, e, 10 + i * 0.2f, 0);
    }
    CHECK(t.layer() == 60);
}

TEST_CASE("wiper: pas deux nettoyages dans la même couche (audit du 22/12, n° 9)") {
    Trigger t;
    float e = 0;
    for (int i = 1; i <= 20; ++i) {
        CHECK_FALSE(layer(t, e, i * 0.2f, 20));
    }
    CHECK_FALSE(t.just_cleaned());
    (void)t.move(10, 10, e, 20, 10, 21 * 0.2f, e + 1, 20); // la 21e couche commence : dû
    e += 1;
    t.cleaned(); // l'arrêt du mode Soigné vient de nettoyer
    CHECK(t.just_cleaned());
    CHECK_FALSE(layer(t, e, 21 * 0.2f, 20));
    for (int i = 22; i <= 40; ++i) {
        CHECK_FALSE(layer(t, e, i * 0.2f, 20));
    }
    CHECK(layer(t, e, 41 * 0.2f, 20));
}

TEST_CASE("wiper: après une coupure, la pièce déjà là interdit le plateau (audit du 22/12, n° 1)") {
    Trigger t;
    t.forget_printed(); // on_print_start(false), à la reprise
    float e = 0;
    for (int i = 200; i <= 240; ++i) { // la suite, loin de l'essuyeur
        (void)t.move(100, 200, e, 120, 200, i * 0.2f, e + 1, 0);
        e += 1;
    }
    CHECK(on_brush(t.printed(), 48.f) == Refusal::print_near);
    CHECK(check(Mount::frame, 0, 3, 0, t.printed(), 48.f, 100, false) == Refusal::none); // essuyeur du châssis : le plateau ne remonte pas
}

TEST_CASE("essuyeur : préréglages de la communauté (30/12)") {
    using namespace od3d::wiper;
    const auto check_all = [](std::span<const Preset> presets) {
        for (const Preset &p : presets) {
            CAPTURE(p.name);
            Saved old = with_preset(Saved {}, Kind::brush);
            old.known = Saved::corner_a | Saved::corner_b | Saved::height;
            old.z = 300;
            old.every = 150;
            old.rows = 2;
            const Saved s = with_preset(old, p);
            CHECK(s.every == 150); // le reste des réglages ne bouge pas
            CHECK(s.rows == 0);
            CHECK(matches(s, p));
            CHECK(only_size(s) == !p.known);
            // Sur le plateau, rien ne part avant que la hauteur soit montrée ; la buse reste dans sa course (Y -19)
            CHECK(placed(s) == (p.mount == Mount::frame));
            CHECK(rect(s).y0 >= -19.f);
            CHECK(rect(s).x1 <= 252.f);
            const Rect r = rect(s);
            CHECK(r.x1 - r.x0 >= min_length_mm);
            CHECK(r.x1 - r.x0 <= max_length_mm);
        }
    };
    check_all(core_one_known);
    check_all(core_one_more);
    check_all(core_one_l_known);
    CHECK_FALSE(matches(Saved {}, core_one_known[1]));
    // Un tampon montré par un coin : le même nom ensuite
    Saved s = with_preset(Saved {}, core_one_known[0]);
    s.ax = to_saved(100.f - a1_length);
    s.ay = to_saved(-11.f - a1_width);
    s.bx = to_saved(100.f);
    s.by = to_saved(-11.f);
    s.known = 7;
    CHECK(matches(s, core_one_known[0]));
    CHECK_FALSE(only_size(s));
}
