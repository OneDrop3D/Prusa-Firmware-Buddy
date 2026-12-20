// OneDrop3D (F44) : maillage du plateau gardé et repris, partie pure : conditions, couverture, points de contrôle
#include <feature/od3d/mesh_memory_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <utility>

using namespace od3d::mesh_memory;
using Catch::Matchers::WithinAbs;

namespace {

constexpr uint32_t hour = 3600;

/// Maillage gardé : plateau à 60 °C, chambre à 25 °C, PLA (palpage à 170 °C), buse de 0,4 mm, il y a une heure
Record stored_record() {
    Record r;
    r.version = Record::current_version;
    r.time = 1'800'000'000;
    r.bed_c10 = 600;
    r.chamber_c10 = 250;
    r.probe_c = 170;
    r.nozzle_um = 400;
    r.flags = 0b100;
    for (size_t iy = 1; iy <= 4; ++iy) {
        for (size_t ix = 1; ix <= 4; ++ix) {
            r.valid |= major_bit(index_of(ix, iy));
            r.z_um[index_of(ix, iy)] = int16_t(-100 + 20 * int(ix) - 10 * int(iy)); // plateau incliné
        }
    }
    return r;
}

Record now_record() {
    Record n = stored_record();
    n.time += hour;
    n.valid = 0;
    n.z_um = {};
    return n;
}

uint64_t square(size_t x0, size_t y0, size_t x1, size_t y1) {
    uint64_t m = 0;
    for (size_t iy = y0; iy <= y1; ++iy) {
        for (size_t ix = x0; ix <= x1; ++ix) {
            m |= major_bit(index_of(ix, iy));
        }
    }
    return m;
}

} // namespace

TEST_CASE("maillage gardé : conditions de reprise") {
    const Record s = stored_record();
    Record n = now_record();
    CHECK(compare(s, n, 24 * hour) == Refusal::none);
    CHECK(compare(s, n, 0) == Refusal::disabled);
    CHECK(compare(Record {}, n, 24 * hour) == Refusal::empty);
    CHECK(compare(s, n, hour - 1) == Refusal::too_old);

    n = now_record();
    n.time = 0; // heure pas encore reçue
    CHECK(compare(s, n, 24 * hour) == Refusal::clock);
    n.time = s.time - 10; // horloge revenue en arrière
    CHECK(compare(s, n, 24 * hour) == Refusal::too_old);

    n = now_record();
    n.bed_c10 = 650; // +5 °C : encore bon
    CHECK(compare(s, n, 24 * hour) == Refusal::none);
    n.bed_c10 = 651;
    CHECK(compare(s, n, 24 * hour) == Refusal::bed);
    n.bed_c10 = 850; // PETG
    CHECK(compare(s, n, 24 * hour) == Refusal::bed);

    n = now_record();
    n.chamber_c10 = 310;
    CHECK(compare(s, n, 24 * hour) == Refusal::chamber);
    n.chamber_c10 = no_temperature; // capteur disparu
    CHECK(compare(s, n, 24 * hour) == Refusal::chamber);

    n = now_record();
    n.probe_c = 176;
    CHECK(compare(s, n, 24 * hour) == Refusal::probe_temperature);
    n = now_record();
    n.nozzle_um = 600;
    CHECK(compare(s, n, 24 * hour) == Refusal::nozzle);
    n = now_record();
    n.flags = 0b101; // buse trempée
    CHECK(compare(s, n, 24 * hour) == Refusal::nozzle);
    n = now_record();
    n.flags = 0; // dilatation de la buse (F2) coupée depuis
    CHECK(compare(s, n, 24 * hour) == Refusal::nozzle);
    n = now_record();
    n.probe_offset_um = 20;
    CHECK(compare(s, n, 24 * hour) == Refusal::z_offset);
}

TEST_CASE("maillage gardé : couverture de la zone à palper") {
    const Record s = stored_record();
    CHECK(covers(s, square(1, 1, 4, 4)) == Refusal::none);
    CHECK(covers(s, square(2, 2, 4, 3)) == Refusal::none); // 6 points : 4 contrôlés, 2 gagnés
    CHECK(covers(s, square(2, 2, 3, 3)) == Refusal::too_few_points); // 4 points (IMP-304 : 4 contrôles) : tout palper
    CHECK(covers(s, square(1, 1, 5, 4)) == Refusal::not_covered); // pièce plus à droite
    CHECK(covers(s, square(2, 2, 4, 2)) == Refusal::too_few_points); // 3 points : autant les palper
    CHECK(covers(s, 0) == Refusal::too_few_points);
}

TEST_CASE("maillage gardé : points de contrôle aux coins et au centre") {
    const uint64_t c = pick_checks(square(1, 1, 4, 4));
    CHECK(c == (major_bit(index_of(1, 1)) | major_bit(index_of(4, 4)) | major_bit(index_of(4, 1)) | major_bit(index_of(2, 2))));
    CHECK(pick_checks(square(0, 0, 6, 6)) == (major_bit(index_of(0, 0)) | major_bit(index_of(6, 6)) | major_bit(index_of(6, 0)) | major_bit(index_of(3, 3))));
    // Une seule rangée : les deux bouts, le milieu, puis le plus loin des trois
    const uint64_t row = pick_checks(square(1, 3, 5, 3));
    CHECK(row == (major_bit(index_of(1, 3)) | major_bit(index_of(5, 3)) | major_bit(index_of(3, 3)) | major_bit(index_of(2, 3))));
    CHECK(pick_checks(0) == 0);
    CHECK(pick_checks(major_bit(index_of(2, 2))) == major_bit(index_of(2, 2)));
}

TEST_CASE("maillage gardé : palpage de contrôle") {
    const Record s = stored_record();
    const uint64_t checks = pick_checks(square(1, 1, 4, 4));
    std::array<float, majors> fresh;
    const auto probe = [&](float offset, float bump_at_44) {
        fresh.fill(NAN);
        for (size_t i = 0; i < majors; ++i) {
            if (checks & major_bit(i)) {
                fresh[i] = from_um(s.z_um[i]) + offset + (i == index_of(4, 4) ? bump_at_44 : 0.f);
            }
        }
        return evaluate(s, checks, fresh);
    };
    // Origine Z prise 12 µm plus bas : tout le maillage décalé d'autant, repris
    Check c = probe(0.012f, 0.f);
    CHECK(c.refusal == Refusal::none);
    CHECK_THAT(c.offset_mm, WithinAbs(0.012, 1e-5));
    CHECK_THAT(c.spread_mm, WithinAbs(0.0, 1e-5));
    // Un coin qui a bougé de 0,05 mm (plaque, plateau) : tout repalper
    c = probe(0.f, 0.05f);
    CHECK(c.refusal == Refusal::check_spread);
    CHECK(c.spread_mm > check_spread_mm);
    // Petit bruit de palpage : repris
    CHECK(probe(0.f, 0.015f).refusal == Refusal::none);
    // Tout plus haut de 0,08 mm (autre plaque) : tout repalper
    CHECK(probe(0.08f, 0.f).refusal == Refusal::check_offset);
    // IMP-304 : plateau bombé de 0,03 mm au centre, coins inchangés : les 3 coins seuls l'auraient repris
    fresh.fill(NAN);
    for (size_t i = 0; i < majors; ++i) {
        if (checks & major_bit(i)) {
            fresh[i] = from_um(s.z_um[i]) + (i == index_of(2, 2) ? 0.03f : 0.f);
        }
    }
    CHECK(evaluate(s, checks, fresh).refusal == Refusal::check_spread);
    // Point de contrôle pas palpé (arrêt) : refus
    fresh.fill(NAN);
    CHECK(evaluate(s, checks, fresh).refusal == Refusal::probing);
}

TEST_CASE("maillage gardé : unités") {
    CHECK(to_um(0.1234f) == 123);
    CHECK(to_um(-0.0006f) == -1);
    CHECK(to_um(NAN) == 0);
    CHECK(to_um(100.f) == 32000);
    CHECK_THAT(from_um(-250), WithinAbs(-0.25, 1e-6));
    CHECK(to_c10(60.04f) == 600);
    CHECK(to_c10(NAN) == no_temperature);
    CHECK(Record {}.empty());
    CHECK_FALSE(stored_record().empty());
}

TEST_CASE("maillage gardé : proposé avant l'impression") {
    const Record s = stored_record();
    Record n = now_record();
    // Plateau froid, chambre et buse pas encore chauffées : vérifiés au G29, pas avant
    n.bed_c10 = 220;
    n.chamber_c10 = no_temperature;
    n.probe_c = 0;
    CHECK(compare_before_print(s, n, 24 * hour) == Refusal::none);
    CHECK(compare(s, n, 24 * hour) == Refusal::bed);
    // Le reste refuse dès « Avant l'impression » : la ligne n'est pas montrée
    CHECK(compare_before_print(s, n, 0) == Refusal::disabled);
    CHECK(compare_before_print(Record {}, n, 24 * hour) == Refusal::empty);
    CHECK(compare_before_print(s, n, hour - 1) == Refusal::too_old);
    n.nozzle_um = 600;
    CHECK(compare_before_print(s, n, 24 * hour) == Refusal::nozzle);
    n = now_record();
    n.sheet = 1; // autre plaque
    CHECK(compare_before_print(s, n, 24 * hour) == Refusal::nozzle);
    n = now_record();
    n.probe_offset_um = 20; // MOUV-2 : Live Z de l'impression d'avant, remis à 0 au départ : vérifié au G29 seulement
    CHECK(compare_before_print(s, n, 24 * hour) == Refusal::none);
    CHECK(compare(s, n, 24 * hour) == Refusal::z_offset);
}

TEST_CASE("maillage gardé : le choix vaut pour l'impression demandée juste après") {
    PrintChoice c;
    c.on_print_request(); // sans « Avant l'impression » : le réglage
    CHECK_FALSE(c.current().has_value());

    c.choose(false); // « Maillage : nouveau » (plaque changée)
    CHECK_FALSE(c.current().has_value()); // rien avant la demande : un G29 en cours n'est pas touché
    c.on_print_request();
    CHECK(c.current() == false);
    CHECK(c.current() == false); // G29 P1 puis G29 P1 … C de la même impression
    c.on_print_request(); // impression suivante par PrusaLink, réimpression, Connect : le réglage
    CHECK_FALSE(c.current().has_value());

    c.choose(true); // « Maillage : repris »
    c.on_print_request();
    CHECK(c.current() == true);

    c.choose(false);
    c.choose(true); // l'interrupteur rebasculé avant « Imprimer »
    c.on_print_request();
    CHECK(c.current() == true);
}

TEST_CASE("maillage gardé : âge maximal selon le réglage et le choix") {
    // Sans choix : le réglage, désactivé = pas de reprise (comme avant)
    CHECK(max_age_s(0, std::nullopt) == 0);
    CHECK(max_age_s(24, std::nullopt) == 24 * hour);
    // « Nouveau » : palpage complet, même réglage actif
    CHECK(max_age_s(24, false) == 0);
    CHECK(max_age_s(0, false) == 0);
    // « Repris » : l'âge du réglage, ou le plus long proposé s'il est désactivé
    CHECK(max_age_s(6, true) == 6 * hour);
    CHECK(max_age_s(0, true) == uint32_t(chosen_max_age_hours) * hour);
    // Proposé avant l'impression réglage désactivé : maillage de 48 h repris si on le choisit
    Record n = now_record();
    n.time += 47 * hour;
    CHECK(compare_before_print(stored_record(), n, max_age_s(0, true)) == Refusal::none);
    CHECK(compare_before_print(stored_record(), n, max_age_s(24, true)) == Refusal::too_old);
}

// ---- S3 : un point plus haut que le reste ----

namespace {

/// Plateau de 7 × 7 points : z(ix, iy) en µm
template <class F>
Record bed(F z, uint64_t valid = square(0, 0, 6, 6)) {
    Record r;
    r.version = Record::current_version;
    r.valid = valid;
    for (size_t i = 0; i < majors; ++i) {
        r.z_um[i] = (valid & major_bit(i)) ? int16_t(std::lround(z(int(i % majors_x), int(i / majors_x)))) : 0;
    }
    return r;
}

/// Bombé de 0,3 mm du centre au milieu d'un bord (0,6 aux coins), incliné, palpage dispersé de ± 0,02 mm
float usual(int x, int y) {
    const float dx = float(x - 3) / 3.f, dy = float(y - 3) / 3.f;
    return -300.f * (dx * dx + dy * dy) + 40.f * float(x) - 25.f * float(y) + float((x * 37 + y * 61 + x * y * 23) % 41 - 20);
}

Record with_bump(Record r, size_t ix, size_t iy, int um) {
    r.z_um[index_of(ix, iy)] = int16_t(r.z_um[index_of(ix, iy)] + um);
    return r;
}

} // namespace

TEST_CASE("bosse : un plateau normal ne prévient jamais") {
    CHECK_FALSE(find_bump(bed([](int, int) { return 0.f; }), nullptr).found);
    CHECK(find_bump(bed([](int x, int y) { return 500.f * float(x) - 300.f * float(y); }), nullptr).um == 0); // penché
    CHECK_FALSE(find_bump(bed(usual), nullptr).found); // bombé
    CHECK_FALSE(find_bump(bed([](int x, int y) { return -usual(x, y); }), nullptr).found); // creusé
    CHECK_FALSE(find_bump(bed([](int x, int) { return x == 3 ? 400.f : 0.f; }), nullptr).found); // un pli, pas un point
    CHECK_FALSE(find_bump(bed([](int x, int y) { return (x + y) % 2 ? 120.f : -120.f; }), nullptr).found); // irrégulier partout
    CHECK_FALSE(find_bump(with_bump(bed(usual), 3, 3, -400), nullptr).found); // un creux n'est pas une saleté
}

TEST_CASE("bosse : miette au centre, au bord, dans un coin") {
    Bump b = find_bump(with_bump(bed(usual), 3, 3, 250), nullptr);
    CHECK(b.found);
    CHECK(b.at == index_of(3, 3));
    CHECK_FALSE(find_bump(with_bump(bed(usual), 3, 3, 80), nullptr).found); // trop petite pour être sûre
    // Au bord et au coin, la droite est prolongée : il faut le double
    for (const auto &[x, y] : { std::pair<size_t, size_t> { 0, 3 }, { 6, 2 }, { 4, 0 }, { 2, 6 }, { 0, 0 }, { 6, 0 }, { 0, 6 }, { 6, 6 } }) {
        b = find_bump(with_bump(bed(usual), x, y, 500), nullptr);
        CHECK(b.found);
        CHECK(b.at == index_of(x, y));
        CHECK_FALSE(find_bump(with_bump(bed(usual), x, y, 150), nullptr).found);
    }
}

TEST_CASE("bosse : maillage partiel") {
    // Petite pièce : 3 × 3 points
    const uint64_t small = square(2, 2, 4, 4);
    CHECK_FALSE(find_bump(bed(usual, small), nullptr).found);
    Bump b = find_bump(with_bump(bed(usual, small), 3, 3, 250), nullptr);
    CHECK(b.found);
    CHECK(b.at == index_of(3, 3));
    b = find_bump(with_bump(bed(usual, small), 4, 2, 500), nullptr);
    CHECK(b.found);
    CHECK(b.at == index_of(4, 2));
    // Zone de la purge détachée de la pièce, points pas palpés (NAN) au milieu
    const uint64_t holes = (square(0, 2, 6, 6) & ~major_bit(index_of(2, 4)) & ~major_bit(index_of(5, 3))) | square(4, 0, 6, 0);
    CHECK_FALSE(find_bump(bed(usual, holes), nullptr).found);
    b = find_bump(with_bump(bed(usual, holes), 3, 4, 500), nullptr); // à côté d'un trou
    CHECK(b.found);
    CHECK(b.at == index_of(3, 4));
    CHECK_FALSE(find_bump(with_bump(bed(usual, holes), 1, 4, 500), nullptr).found); // entre le bord et le trou : pas jugé
    // Deux rangées ou rien : pas de quoi juger
    CHECK_FALSE(find_bump(with_bump(bed(usual, square(0, 3, 6, 4)), 3, 3, 900), nullptr).found);
    CHECK_FALSE(find_bump(Record {}, nullptr).found);
}

TEST_CASE("bosse : comparée au maillage gardé") {
    // Plateau très irrégulier, mais connu : seul ce qui a changé compte
    const auto rough = [](int x, int y) { return usual(x, y) + ((x * 3 + y * 5) % 4 ? 0.f : 180.f); };
    const Record kept = bed(rough);
    const auto again = [&](int x, int y) { return rough(x, y) + 45.f + 6.f * float(x) + float((x * 13 + y * 29) % 17 - 8); };
    CHECK_FALSE(find_bump(bed(again), &kept).found); // origine et pente un peu différentes, palpage à ± 0,01 mm
    const Bump b = find_bump(with_bump(bed(again), 2, 4, 130), &kept);
    CHECK(b.found); // plus fin que sans lui
    CHECK(b.at == index_of(2, 4));
    CHECK(find_bump(with_bump(bed(again), 6, 6, 260), &kept).at == index_of(6, 6));
    // Le maillage gardé avait la miette, elle est partie : pas d'alerte
    const Record dirty = with_bump(kept, 2, 4, 250);
    CHECK_FALSE(find_bump(bed(again), &dirty).found);
}
