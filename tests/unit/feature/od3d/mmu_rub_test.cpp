// OneDrop3D (T188) : test de frottement du MMU, conduite du test et analyse des cycles (relecture :
// audit-2026-12-16/RELECTURE_T188.md).
#include <feature/od3d/mmu_rub_od3d.hpp> // Measurement::interrupted (N5), et tout mmu_rub_math_od3d.hpp

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace od3d::mmu_rub;
using Check = od3d::mmu_speed::Result; ///< les refus de N4, lus avant chaque cycle

namespace {

/// n cycles réguliers : entrée dans le sélecteur 2 s, arrivée à l'extrudeur 1,2 s, retour 5 s, cycle entier 30 s
std::vector<Times> regular(size_t n) {
    return std::vector<Times>(n, Times { 2000, 1200, 5000, 30000 });
}

Report of(const std::vector<Times> &cycles, uint8_t errors = 0, uint8_t retries = 0, std::vector<Mark> marks = {}, uint8_t speed = 95, bool load_error = false) {
    return analyse(cycles, errors, retries, marks, speed, load_error);
}

/// Un cycle ordinaire vu par le suivi, à partir de t0 : P5 2 s, P6 4 s, P28 1,2 s, autre 3 s (extrudeur), P3 5 s,
/// autre 1 s ; rend la fin
uint32_t ordinary_cycle(Tracker &t, uint32_t t0) {
    t.begin(t0);
    t.sample(Phase::other, ErrorSeen::none, t0);
    t.sample(Phase::selector, ErrorSeen::none, t0 + 500);
    t.sample(Phase::tube, ErrorSeen::none, t0 + 2500);
    t.sample(Phase::extruder, ErrorSeen::none, t0 + 6500);
    t.sample(Phase::other, ErrorSeen::none, t0 + 7700);
    t.sample(Phase::unload, ErrorSeen::none, t0 + 10700);
    t.sample(Phase::other, ErrorSeen::none, t0 + 15700);
    t.end(t0 + 16700);
    return t0 + 16700;
}

} // namespace

// ---- Conduite du test ----

TEST_CASE("mmu_rub: phase times of a cycle (P5, P6, P28, other, P3)") {
    Tracker t;
    ordinary_cycle(t, 1000);
    CHECK(t.ms()[uint8_t(Phase::selector)] == 2000);
    CHECK(t.ms()[uint8_t(Phase::extruder)] == 1200);
    CHECK(t.ms()[uint8_t(Phase::unload)] == 5000);
    CHECK(t.selector_entries() == 1);
    CHECK(t.error() == ErrorSeen::none);

    // Le cycle suivant repart de zéro ; une phase en cours au début ne compte que depuis le début du cycle
    t.begin(20000);
    t.sample(Phase::unload, ErrorSeen::none, 20000);
    t.end(20400);
    CHECK(t.ms()[uint8_t(Phase::unload)] == 400);
    CHECK(t.ms()[uint8_t(Phase::selector)] == 0);
    t.begin(30000); // déjà en P3 au début : son temps compte depuis le début du cycle
    t.end(30250);
    CHECK(t.ms()[uint8_t(Phase::unload)] == 250);

    // Relecture du compteur de temps qui repasse par zéro
    Tracker w;
    w.begin(UINT32_MAX - 99);
    w.sample(Phase::extruder, ErrorSeen::none, UINT32_MAX - 99);
    w.end(400);
    CHECK(w.ms()[uint8_t(Phase::extruder)] == 500);
}

TEST_CASE("mmu_rub: entries into P5 reveal a load taken again") {
    Tracker t;
    t.begin(0);
    t.sample(Phase::selector, ErrorSeen::none, 100);
    t.sample(Phase::tube, ErrorSeen::none, 2000);
    t.sample(Phase::selector, ErrorSeen::none, 2100); // le MMU reprend le chargement
    t.sample(Phase::selector, ErrorSeen::none, 2200); // même valeur relue : pas une nouvelle entrée
    t.sample(Phase::other, ErrorSeen::none, 4000);
    t.sample(Phase::selector, ErrorSeen::none, 9000);
    t.end(10000);
    CHECK(t.selector_entries() == 3);
    CHECK(t.ms()[uint8_t(Phase::selector)] == 1900 + 1900 + 1000);
    // Déjà en P5 au début d'un cycle : une entrée
    t.begin(20000);
    t.end(20100);
    CHECK(t.selector_entries() == 1);
}

TEST_CASE("mmu_rub: the error screen and its kind are kept for the cycle") {
    Tracker t;
    t.begin(0);
    t.sample(Phase::selector, ErrorSeen::none, 100);
    t.sample(Phase::other, ErrorSeen::other, 2000);
    CHECK(t.error() == ErrorSeen::other);
    t.sample(Phase::other, ErrorSeen::load, 2100); // une erreur du trajet du filament reste la plus parlante
    t.sample(Phase::other, ErrorSeen::other, 2200);
    t.sample(Phase::unload, ErrorSeen::none, 3000);
    t.end(4000);
    CHECK(t.error() == ErrorSeen::load);
    t.begin(5000);
    CHECK(t.error() == ErrorSeen::none);
}

TEST_CASE("mmu_rub: the kind of error, read on the MMU code (N2)") {
    // L'imprimante pose LOAD_TO_EXTRUDER_FAILED quand le T est fini : le MMU est à OK. Trajet du filament
    CHECK(error_of(ErrorCode::OK) == ErrorSeen::load);
    CHECK(error_of(ErrorCode::LOAD_TO_EXTRUDER_FAILED) == ErrorSeen::load);
    CHECK(error_of(ErrorCode::FINDA_DIDNT_SWITCH_OFF) == ErrorSeen::load); // au retour
    CHECK(error_of(ErrorCode::FSENSOR_DIDNT_SWITCH_ON) == ErrorSeen::load);
    CHECK(error_of(ErrorCode::FSENSOR_DIDNT_SWITCH_OFF) == ErrorSeen::load);
    CHECK(error_of(ErrorCode::STALLED_PULLEY) == ErrorSeen::load);
    CHECK(error_of(ErrorCode::MOVE_PULLEY_FAILED) == ErrorSeen::load);
    // Une erreur de l'imprimante sans erreur du MMU (communication, PROTOCOL_ERROR) : le MMU est encore à RUNNING
    CHECK(error_of(ErrorCode::RUNNING) == ErrorSeen::other);
    CHECK(error_of(ErrorCode::FINDA_DIDNT_SWITCH_ON) == ErrorSeen::other); // au chargement, à 20 mm/s
    CHECK(error_of(ErrorCode::MOVE_SELECTOR_FAILED) == ErrorSeen::other);
    CHECK(error_of(ErrorCode::HOMING_IDLER_FAILED) == ErrorSeen::other);

    // M1 : l'erreur de communication n'amène plus le conseil de vitesse
    Tracker t;
    t.begin(0);
    t.sample(Phase::selector, ErrorSeen::none, 100);
    t.sample(Phase::other, error_of(ErrorCode::RUNNING), 2000);
    t.end(3000);
    const CycleEnd e = classify(t, false, true, false, false);
    CHECK(e.error);
    CHECK_FALSE(e.load_error);
    CHECK_FALSE(of(regular(10), 1, 0, {}, 115, e.load_error).advise_prusa_speed);
}

TEST_CASE("mmu_rub: a cycle is an error, a hidden retry or kept") {
    Tracker t;
    ordinary_cycle(t, 0);
    CycleEnd e = classify(t, false, false, false, false);
    CHECK_FALSE(e.error);
    CHECK(e.retries == 0);
    CHECK(e.keep);

    // B1 : le 1er cycle place le sélecteur, ses temps sont jetés ; il compte pour le reste
    e = classify(t, false, false, false, true);
    CHECK_FALSE(e.keep);
    CHECK_FALSE(e.error);

    // B2 : le MMU a repris seul (ErrorReports bouge, pas d'écran) : une reprise, le test continue, temps jetés
    e = classify(t, false, true, false, false);
    CHECK_FALSE(e.error);
    CHECK(e.retries == 1);
    CHECK_FALSE(e.keep);
    // Échec de chargement repris par l'imprimante, sans écran
    CHECK(classify(t, false, false, true, false).retries == 1);

    // C1 : deux entrées en P5 de plus, sans rien compter chez Prusa : deux reprises
    Tracker r;
    r.begin(0);
    for (uint32_t k = 0; k < 3; ++k) {
        r.sample(Phase::selector, ErrorSeen::none, 1000 + 10000 * k);
        r.sample(Phase::unload, ErrorSeen::none, 5000 + 10000 * k);
    }
    r.end(40000);
    e = classify(r, false, false, false, false);
    CHECK(e.retries == 2);
    CHECK_FALSE(e.keep);

    // Écran d'erreur : erreur ; M3 : ses reprises comptent aussi ; ErrorReports qui bouge n'ajoute rien
    r.sample(Phase::other, ErrorSeen::load, 41000);
    r.end(42000);
    e = classify(r, false, true, true, false);
    CHECK(e.error);
    CHECK(e.load_error);
    CHECK(e.retries == 2);
    CHECK_FALSE(e.keep);
    Tracker s;
    s.begin(0);
    s.sample(Phase::selector, ErrorSeen::none, 100);
    s.sample(Phase::other, ErrorSeen::other, 3000);
    s.end(4000);
    e = classify(s, false, true, false, false);
    CHECK(e.error);
    CHECK_FALSE(e.load_error);
    CHECK(e.retries == 0);

    // Coupure de courant : erreur
    CHECK(classify(t, true, false, false, false).error);
}

TEST_CASE("mmu_rub: a press goes to the phase active 700 ms before it (M6)") {
    Tracker t;
    t.begin(0);
    t.sample(Phase::tube, ErrorSeen::none, 1000);
    t.sample(Phase::extruder, ErrorSeen::none, 5000);
    CHECK(t.phase_at(5100) == Phase::tube); // le bruit était en fin de tube
    CHECK(t.phase_at(5699) == Phase::tube);
    CHECK(t.phase_at(5700) == Phase::extruder);
    CHECK(t.phase() == Phase::extruder);
}

TEST_CASE("mmu_rub: every press is counted, 32 kept (M4)") {
    Marks m;
    for (uint8_t i = 0; i < 40; ++i) {
        m.add(Mark { .cycle = uint8_t(i / 4 + 1), .phase = i < 20 ? Phase::tube : Phase::unload });
    }
    CHECK(m.presses == 40);
    CHECK(m.kept == max_marks);
    CHECK(m.span().size() == max_marks);
    CHECK(m.span().back().cycle == 8);
    const auto kept = m.span();
    const Report r = of(regular(10), 0, 0, std::vector<Mark>(kept.begin(), kept.end()));
    CHECK(r.marks[uint8_t(Phase::tube)] == 20);
    CHECK(r.marks[uint8_t(Phase::unload)] == 12);
    CHECK(r.most_marked == Phase::tube);
}

TEST_CASE("mmu_rub: before each cycle, the filament comes back first (C2)") {
    // Au départ (done = 0), les refus sont déjà traités
    CHECK(next(0, 25, false, Check::none) == Next::cycle);
    CHECK(next(0, 25, true, Check::none) == Next::stopped);
    CHECK(next(3, 25, false, Check::none) == Next::cycle);
    // Arrêt demandé, filament pas revenu : not_back d'abord
    CHECK(next(6, 25, true, Check::refused_extruder) == Next::not_back);
    CHECK(next(6, 25, true, Check::refused_selector) == Next::not_back);
    CHECK(next(6, 25, true, Check::none) == Next::stopped);
    // Après le dernier cycle aussi
    CHECK(next(25, 25, false, Check::refused_extruder) == Next::not_back);
    CHECK(next(25, 25, true, Check::none) == Next::done);
    // MMU ou capteur illisibles : le retour du filament ne peut pas être vérifié
    CHECK(next(6, 25, true, Check::refused_sensor) == Next::refused);
    CHECK(next(25, 25, false, Check::refused_mmu) == Next::refused);
    // Une impression en attente : seulement entre deux cycles
    CHECK(next(6, 25, false, Check::refused_printing) == Next::refused);
    CHECK(next(6, 25, true, Check::refused_printing) == Next::stopped);
    CHECK(next(25, 25, false, Check::refused_printing) == Next::done);
}

TEST_CASE("mmu_rub: after the last cycle, a refusal keeps the verdict (N5)") {
    // MMU qui se reconnecte après le 25e cycle : le test s'arrête sur le refus (retour du filament pas vérifié)...
    CHECK(next(25, 25, false, Check::refused_mmu) == Next::refused);
    Measurement m { .result = Result::refused_mmu, .cycles = 25, .done = 25 };
    CHECK_FALSE(m.interrupted()); // ... mais il est complet : le verdict reste, le refus va dans la note
    m.result = Result::refused_sensor;
    CHECK_FALSE(m.interrupted());
    // En route, un refus interrompt le test
    m.done = 7;
    CHECK(m.interrupted());
    m.result = Result::refused_printing;
    CHECK(m.interrupted());
    // not_back passe avant, après le dernier cycle aussi ; ce n'est pas un refus
    CHECK(next(25, 25, false, Check::refused_extruder) == Next::not_back);
    m.result = Result::not_back;
    CHECK_FALSE(m.interrupted());
    // Ni une fin ordinaire, ni un arrêt, ni une erreur
    for (const Result r : { Result::done, Result::stopped, Result::error }) {
        m.result = r;
        CHECK_FALSE(m.interrupted());
    }
}

TEST_CASE("mmu_rub: test length from the cycle measured by N4 (M7)") {
    using Saved = od3d::mmu_speed::Saved;
    CHECK(minutes(25, Saved {}) == 13); // 31 s par cycle sans mesure
    CHECK(minutes(10, Saved {}) == 5);
    CHECK(minutes(50, Saved { .speed = 110, .prusa_ds = 312, .cycle_ds = 288 }) == 24);
    CHECK(minutes(25, Saved { .speed = 0, .prusa_ds = 330 }) == 14);
}

// ---- Analyse ----

TEST_CASE("mmu_rub: median, min and max of each phase") {
    std::vector<uint16_t> odd { 300, 100, 200 };
    PhaseStats s = stats_of(odd, 600);
    CHECK(s.min == 100);
    CHECK(s.median == 200);
    CHECK(s.max == 300);

    std::vector<uint16_t> even { 400, 100, 300, 200 };
    s = stats_of(even, 600);
    CHECK(s.median == 250); // moyenne des deux du milieu
    CHECK(s.min == 100);
    CHECK(s.max == 400);

    CHECK(stats_of({}, 600).median == 0);

    auto cycles = regular(5);
    cycles[1][0] = 2400;
    cycles[3][2] = 4800;
    const Report r = of(cycles);
    CHECK(r.measured == 5);
    CHECK(r.stats[0].min == 2000);
    CHECK(r.stats[0].median == 2000);
    CHECK(r.stats[0].max == 2400);
    CHECK(r.stats[1].median == 1200);
    CHECK(r.stats[2].min == 4800);
    CHECK(r.stats[2].max == 5000);
}

TEST_CASE("mmu_rub: the whole cycle has its statistics, never a verdict") {
    auto cycles = regular(10);
    cycles[3][timed] = 31000;
    cycles[8][timed] = 65000; // un cycle bien plus long : seules ses phases comptent pour le verdict
    const Report r = of(cycles);
    CHECK(r.stats[timed].min == 30000);
    CHECK(r.stats[timed].median == 30000);
    CHECK(r.stats[timed].max == 65000);
    CHECK(r.stats[timed].irregular == 0);
    CHECK(r.verdict == Verdict::regular);
}

TEST_CASE("mmu_rub: a cycle is irregular above the median plus its phase threshold") {
    CHECK(irregular_ms[uint8_t(Phase::selector)] == 600);
    CHECK(irregular_ms[uint8_t(Phase::extruder)] == 1000);
    CHECK(irregular_ms[uint8_t(Phase::unload)] == 600);

    auto cycles = regular(10);
    cycles[2][0] = 2000 + 600; // à la limite : régulier
    cycles[4][1] = 1200 + 1000;
    cycles[6][2] = 5000 + 600;
    Report r = of(cycles);
    CHECK(r.stats[0].irregular == 0);
    CHECK(r.stats[1].irregular == 0);
    CHECK(r.stats[2].irregular == 0);
    CHECK(r.verdict == Verdict::regular);

    cycles[2][0] = 2000 + 601;
    r = of(cycles);
    CHECK(r.stats[0].irregular == 1);
    CHECK(r.verdict == Verdict::slip_load);

    // 900 ms de trop à l'arrivée à l'extrudeur : sous son seuil (20 mm à 20 mm/s)
    cycles = regular(10);
    cycles[4][1] = 1200 + 900;
    CHECK(of(cycles).verdict == Verdict::regular);
    cycles[4][1] = 1200 + 1001;
    CHECK(of(cycles).verdict == Verdict::slip_load);

    cycles = regular(10);
    cycles[6][2] = 5000 + 601;
    cycles[7][2] = 5000 + 2000;
    r = of(cycles);
    CHECK(r.stats[2].irregular == 2);
    CHECK(r.verdict == Verdict::slip_unload);

    // C3 : plus de la moitié des cycles glissent autant, la médiane monte : rien n'est repéré, d'où « cycles réguliers »
    cycles = regular(25);
    for (size_t i = 0; i < 13; ++i) {
        cycles[i][1] = 1200 + 1500;
    }
    CHECK(of(cycles).verdict == Verdict::regular);
}

TEST_CASE("mmu_rub: one verdict, in the plan's order") {
    auto cycles = regular(10);
    cycles[1][1] = 4000; // aller
    cycles[2][2] = 9000; // retour
    CHECK(of(cycles, 1, 2).verdict == Verdict::error);
    CHECK(of(cycles, 0, 2).verdict == Verdict::slip_load);
    cycles[1][1] = 1200;
    CHECK(of(cycles, 0, 2).verdict == Verdict::slip_unload);
    cycles[2][2] = 5000;
    CHECK(of(cycles, 0, 2).verdict == Verdict::retries);
    CHECK(of(cycles).verdict == Verdict::regular);
}

TEST_CASE("mmu_rub: under 5 timed cycles, no slipping verdict") {
    CHECK(min_cycles == judged_from + 1); // B1 : le 1er n'est pas chronométré
    auto cycles = regular(4);
    cycles[3][1] = 9000;
    Report r = of(cycles);
    CHECK(r.measured == 4);
    CHECK(r.stats[1].irregular == 1); // compté, mais pas jugé
    CHECK(r.verdict == Verdict::too_few);
    CHECK(of(cycles, 0, 1).verdict == Verdict::retries);
    CHECK(of(cycles, 1).verdict == Verdict::error);
    CHECK(of({}).verdict == Verdict::too_few);
    CHECK(of({}).stats[0].max == 0);

    cycles.push_back(Times { 2000, 1200, 5000, 30000 }); // le 5e cycle chronométré : jugé
    CHECK(of(cycles).verdict == Verdict::slip_load);
}

TEST_CASE("mmu_rub: B1, a longer first cycle no longer makes a slip") {
    // 25 cycles : le 1er (sélecteur venu de loin, +1,3 s en P5) est jeté par classify, il reste 24 cycles réguliers
    Tracker t;
    std::vector<Times> kept;
    uint32_t now = 0;
    for (uint8_t i = 0; i < 25; ++i) {
        t.begin(now);
        t.sample(Phase::selector, ErrorSeen::none, now + 100);
        t.sample(Phase::tube, ErrorSeen::none, now + 100 + (i == 0 ? 3300 : 2000));
        t.sample(Phase::extruder, ErrorSeen::none, now + 8000);
        t.sample(Phase::unload, ErrorSeen::none, now + 9200);
        t.sample(Phase::other, ErrorSeen::none, now + 14200);
        t.end(now + 15000);
        if (classify(t, false, false, false, i == 0).keep) {
            kept.push_back(Times { uint16_t(t.ms()[0]), uint16_t(t.ms()[1]), uint16_t(t.ms()[2]), 15000 });
        }
        now += 20000;
    }
    REQUIRE(kept.size() == 24);
    const Report r = of(kept, 0, 0, {}, 115);
    CHECK(r.verdict == Verdict::regular);
    CHECK_FALSE(r.advise_prusa_speed);
}

TEST_CASE("mmu_rub: Prusa speed advised for P28, P3, retries or a load error only (M1)") {
    auto cycles = regular(10);
    CHECK_FALSE(of(cycles, 0, 0, {}, 115).advise_prusa_speed); // cycles réguliers
    CHECK(of(cycles, 0, 1, {}, 115).advise_prusa_speed); // reprises
    CHECK(of(cycles, 1, 0, {}, 115, true).advise_prusa_speed); // erreur du trajet du filament
    CHECK_FALSE(of(cycles, 1, 0, {}, 115, false).advise_prusa_speed); // autre erreur (communication, sélecteur…)
    CHECK_FALSE(of(cycles, 0, 1, {}, 95).advise_prusa_speed); // déjà la vitesse de Prusa
    CHECK_FALSE(of(regular(3), 0, 0, {}, 115).advise_prusa_speed); // trop peu de cycles

    auto p5 = regular(10);
    p5[0][0] = 9000; // P5 avance toujours à 20 mm/s : pas de conseil
    CHECK(of(p5, 0, 0, {}, 115).verdict == Verdict::slip_load);
    CHECK_FALSE(of(p5, 0, 0, {}, 115).advise_prusa_speed);
    auto p28 = regular(10);
    p28[0][1] = 9000;
    CHECK(of(p28, 0, 0, {}, 96).advise_prusa_speed);
    auto p3 = regular(10);
    p3[0][2] = 9000;
    CHECK(of(p3, 0, 0, {}, 96).advise_prusa_speed);
}

TEST_CASE("mmu_rub: 100 cycles, and never more than max_cycles in the statistics") {
    CHECK(max_cycles == 100);
    CHECK(of(regular(99)).measured == 99); // N = 100 : le 1er n'est pas gardé
    auto many = regular(120);
    many[110][1] = 9000; // au-delà de max_cycles : ignoré
    const Report r = of(many);
    CHECK(r.measured == max_cycles);
    CHECK(r.verdict == Verdict::regular);
    CHECK(r.stats[1].max == 1200);
}

TEST_CASE("mmu_rub: rubbing marks counted per phase, the most cited one") {
    const std::vector<Mark> marks {
        { 1, Phase::tube },
        { 2, Phase::unload },
        { 2, Phase::unload },
        { 3, Phase::other },
        { 7, Phase::unload },
        { 9, Phase::tube },
    };
    const Report r = of(regular(10), 0, 0, marks);
    CHECK(r.marks[uint8_t(Phase::selector)] == 0);
    CHECK(r.marks[uint8_t(Phase::extruder)] == 0);
    CHECK(r.marks[uint8_t(Phase::unload)] == 3);
    CHECK(r.marks[uint8_t(Phase::tube)] == 2);
    CHECK(r.marks[uint8_t(Phase::other)] == 1);
    CHECK(r.most_marked == Phase::unload);
    CHECK(r.verdict == Verdict::regular); // les marques ne changent pas le verdict

    // Égalité : la première phase dans l'ordre
    CHECK(of(regular(10), 0, 0, { { 1, Phase::other }, { 2, Phase::extruder } }).most_marked == Phase::extruder);
    // Une phase inconnue compte dans « galet ou extrudeur »
    CHECK(of(regular(10), 0, 0, { { 1, Phase(42) } }).marks[uint8_t(Phase::other)] == 1);
}
