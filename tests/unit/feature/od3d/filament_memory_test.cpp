// OneDrop3D (F43) : filament chargé retenu après un redémarrage, ni rechargement ni purge s'il est déjà dans la buse.
#include <feature/od3d/filament_memory_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <vector>

using namespace od3d::filament_memory;

namespace {

Record pla_in(uint8_t slot) {
    return make_record(Record {}, slot, "PLA", 1'700'000'000);
}

/// Tout d'accord, registres relus : le cas où l'on restaure
BootView agreeing(uint8_t slot) {
    return BootView {
        .stored = pla_in(slot),
        .material_matches = true,
        .finda = true,
        .extruder = true,
        .selector = selector_unknown, // filament dans le sélecteur : le MMU n'a pas refait son origine
        .mmu_busy = false,
        .active_ms = settle_ms,
    };
}

} // namespace

TEST_CASE("mémoire du filament : restauré quand capteurs, MMU et matière sont d'accord") {
    CHECK(boot_decision(agreeing(2)) == Boot::restore);
    BootView v = agreeing(2);
    v.selector = 2; // MMU qui a gardé son origine : même emplacement
    CHECK(boot_decision(v) == Boot::restore);
}

TEST_CASE("mémoire du filament : jamais « chargé » si un capteur ne voit rien") {
    BootView v = agreeing(1);
    v.finda = false;
    CHECK(boot_decision(v) == Boot::forget);
    v = agreeing(1);
    v.extruder = false; // capteur de l'extrudeur vide, inconnu ou coupé
    CHECK(boot_decision(v) == Boot::forget);
}

TEST_CASE("mémoire du filament : oubliée si le MMU contredit l'emplacement ou si la matière a changé") {
    BootView v = agreeing(3);
    v.selector = 0;
    CHECK(boot_decision(v) == Boot::forget);
    v.selector = 5; // parqué : pas de filament dans le sélecteur
    CHECK(boot_decision(v) == Boot::forget);
    v = agreeing(3);
    v.material_matches = false;
    CHECK(boot_decision(v) == Boot::forget);
}

TEST_CASE("mémoire du filament : attend les registres du MMU et la fin de ses commandes ou erreurs") {
    BootView v = agreeing(0);
    v.active_ms = settle_ms - 1; // FINDA vaut 0 avant la 1re lecture
    CHECK(boot_decision(v) == Boot::wait);
    v.finda = false; // même un « rien » trop tôt ne fait rien oublier
    CHECK(boot_decision(v) == Boot::wait);
    v = agreeing(0);
    v.mmu_busy = true;
    CHECK(boot_decision(v) == Boot::wait);
}

TEST_CASE("mémoire du filament : rien d'enregistré, rien à restaurer") {
    BootView v = agreeing(0);
    v.stored = Record {};
    CHECK(boot_decision(v) == Boot::forget);
    v.active_ms = 0;
    CHECK(boot_decision(v) == Boot::forget);
}

TEST_CASE("déjà dans la buse : l'emplacement de Prusa seulement si les capteurs sont d'accord") {
    CHECK(confirmed_slot(2, true, true) == uint8_t(2));
    CHECK_FALSE(confirmed_slot(2, false, true));
    CHECK_FALSE(confirmed_slot(2, true, false));
    CHECK_FALSE(confirmed_slot(0xff, true, true)); // Prusa ne sait rien
}

TEST_CASE("buse : jamais de filament supposé (PA imprimé dans le vide, retour du 23/11)") {
    // MMU actif : Prusa, FINDA et la tête d'accord
    NozzleView v { .mmu_configured = true, .mmu_active = true, .prusa_slot = 2, .finda = true, .extruder = Sensor::has };
    CHECK(nozzle_slot(v) == uint8_t(2));
    v.extruder = Sensor::none;
    CHECK_FALSE(nozzle_slot(v));
    v.extruder = Sensor::unknown; // tête sans réponse : pas confirmé
    CHECK_FALSE(nozzle_slot(v));

    // La cause : MMU activé mais muet (à flasher, M709 S2), Prusa rend l'outil 0 ; la tête même pleine ne dit pas lequel
    v = { .mmu_configured = true, .mmu_active = false, .prusa_slot = 0, .finda = false, .extruder = Sensor::none };
    CHECK_FALSE(nozzle_slot(v));
    v.extruder = Sensor::has;
    CHECK_FALSE(nozzle_slot(v));

    // Sans MMU : l'outil unique, sauf si la tête voit sûrement qu'il est vide ; capteur coupé : comme Prusa
    v = { .mmu_configured = false, .mmu_active = false, .prusa_slot = 0, .finda = false, .extruder = Sensor::none };
    CHECK_FALSE(nozzle_slot(v));
    v.extruder = Sensor::has;
    CHECK(nozzle_slot(v) == uint8_t(0));
    v.extruder = Sensor::unknown;
    CHECK(nozzle_slot(v) == uint8_t(0));
    v.prusa_slot = no_slot;
    CHECK_FALSE(nozzle_slot(v));
}

TEST_CASE("ni rechargement ni purge : même emplacement, même matière") {
    CHECK(skip_reload(2, uint8_t(2), true));
    CHECK_FALSE(skip_reload(2, uint8_t(2), false)); // autre matière demandée : Prusa recharge
    CHECK_FALSE(skip_reload(2, uint8_t(1), true)); // autre emplacement dans la buse
    CHECK_FALSE(skip_reload(2, std::nullopt, true)); // rien de confirmé
}

TEST_CASE("mémoire du filament : effacée pendant une commande, écrite au repos") {
    CHECK(slot_to_keep(true, false, 2, 0) == no_slot);
    CHECK(slot_to_keep(true, true, 2, 0) == no_slot); // 1er changement d'outil de l'impression
    CHECK(slot_to_keep(true, true, 2, print_settle_ms) == no_slot);
    CHECK(slot_to_keep(false, false, 2, 0) == uint8_t(2));
    CHECK(slot_to_keep(false, false, 0xff, 0) == no_slot);
}

TEST_CASE("déchargement : à la température du filament de la buse, jamais devinée") {
    const auto all = [](uint8_t) { return true; };
    CHECK(unload_slot(uint8_t(2), 2, all) == uint8_t(2));
    // Redémarrage avec un filament dans la buse : le sélecteur ne répond pas, la mémoire suffit
    CHECK(unload_slot(uint8_t(2), selector_unknown, all) == uint8_t(2));
    CHECK(unload_slot(uint8_t(2), 5, all) == uint8_t(2)); // sélecteur au parking
    // Changement d'outil interrompu : l'emplacement de Prusa n'est pas sûr, le sélecteur du MMU si
    CHECK(unload_slot(std::nullopt, 0, all) == uint8_t(0));
    // Ni l'un ni l'autre : la question, pas l'emplacement 1
    CHECK_FALSE(unload_slot(std::nullopt, selector_unknown, all));
    CHECK_FALSE(unload_slot(std::nullopt, 5, all));
    CHECK_FALSE(unload_slot(uint8_t(2), 3, all)); // ils se contredisent
    // Emplacement connu, sa matière non
    const auto only_first = [](uint8_t s) { return s == 0; };
    CHECK_FALSE(unload_slot(uint8_t(2), 2, only_first));
    CHECK(unload_slot(uint8_t(0), 0, only_first) == uint8_t(0));
}

TEST_CASE("mémoire du filament : pendant une impression, une minute après le chargement") {
    CHECK_FALSE(slot_to_keep(false, true, 2, 0)); // multicouleur : pas d'écriture à chaque changement
    CHECK_FALSE(slot_to_keep(false, true, 2, print_settle_ms - 1));
    CHECK(slot_to_keep(false, true, 2, print_settle_ms) == uint8_t(2));
    CHECK_FALSE(slot_to_keep(false, true, no_slot, print_settle_ms)); // pas sûr : rien à écrire

    // Coupure de courant au milieu d'une impression d'une couleur : l'emplacement revient au démarrage
    Record stored = *record_update(Record {}, *slot_to_keep(false, true, certain_slot(3, 3), print_settle_ms), "PLA", 1'700'000'000);
    BootView v = agreeing(3);
    v.stored = stored;
    CHECK(boot_decision(v) == Boot::restore);
    // Déjà écrit : pas une 2e fois
    CHECK_FALSE(record_update(stored, *slot_to_keep(false, true, 3, 10 * print_settle_ms), "PLA", 1'700'000'600));
}

TEST_CASE("emplacement sûr : jamais l'ancien d'un changement d'outil interrompu") {
    CHECK(certain_slot(2, no_slot) == 2); // aucun changement commencé (démarrage, reprise)
    CHECK(certain_slot(2, 2) == 2); // dernier changement fini
    CHECK(certain_slot(3, 0) == no_slot); // arrêt pendant le changement 3 → 0 : Prusa garde 3, le MMU charge 0
    CHECK(certain_slot(no_slot, 0) == no_slot);
    CHECK(certain_slot(no_slot, no_slot) == no_slot);
}

TEST_CASE("buse : rien de « chargé » pendant ou après un changement d'outil inachevé") {
    NozzleView v { .mmu_configured = true, .mmu_active = true, .prusa_slot = 3, .changing_slot = 0, .finda = true, .extruder = Sensor::has };
    CHECK_FALSE(nozzle_slot(v)); // capteurs pleins, mais de quel filament ?
    v.changing_slot = 3;
    CHECK(nozzle_slot(v) == uint8_t(3));
    v.changing_slot = no_slot;
    CHECK(nozzle_slot(v) == uint8_t(3));
    // Sans MMU, un ancien changement ne compte pas
    v = { .mmu_configured = false, .mmu_active = false, .prusa_slot = 0, .changing_slot = 3, .finda = false, .extruder = Sensor::has };
    CHECK(nozzle_slot(v) == uint8_t(0));
}

TEST_CASE("mémoire du filament : écrite seulement quand l'emplacement change, matière du chargement gardée") {
    const Record pla2 = pla_in(2);
    CHECK_FALSE(record_update(pla2, 2, "PLA", 1'800'000'000)); // rien de neuf
    CHECK_FALSE(record_update(pla2, 2, "PETG", 1'800'000'000)); // matière changée sur l'emplacement chargé : pas suivie
    CHECK(record_update(pla2, 4, "PETG", 1'800'000'000) == make_record(pla2, 4, "PETG", 1'800'000'000));
    CHECK(record_update(pla2, no_slot, "", 1'800'000'000) == Record {});
    CHECK(record_update(pla2, 0xfe, "", 1'800'000'000) == Record {}); // hors bornes : aucun
    CHECK_FALSE(record_update(Record {}, no_slot, "", 1'800'000'000));
}

TEST_CASE("retour du 25/11 : arrêt pendant le changement PETG → PLA, jamais « PETG chargé » ensuite") {
    // PETG (emplacement 3) gardé dans la buse, enregistré
    Record stored = make_record(Record {}, 3, "PETG", 1'700'000'000);
    // Changement vers le PLA (emplacement 0) : la commande efface l'enregistrement
    stored = *record_update(stored, *slot_to_keep(true, true, certain_slot(3, 0), 0), "", 1'700'000'100);
    CHECK(stored.slot == no_slot);
    // Arrêt de l'impression au milieu : Prusa garde 3, le MMU finit de charger 0. Au repos, rien n'est réécrit
    const auto keep = slot_to_keep(false, false, certain_slot(3, 0), 0);
    REQUIRE(keep);
    CHECK_FALSE(record_update(stored, *keep, "PETG", 1'700'000'200));
    // Au démarrage suivant (mise à jour, flash du MMU) : rien à restaurer, comportement de Prusa
    BootView v = agreeing(3);
    v.stored = stored;
    CHECK(boot_decision(v) == Boot::forget);
    // Premier T de l'impression suivante vers le PETG : déchargé puis rechargé, jamais repris tel quel
    CHECK(start_load(3, 3, 0, true, true) == StartLoad::unload_first);
}

TEST_CASE("retour du 25/11 : matière de l'emplacement chargé changée, filament oublié au démarrage") {
    Record stored = pla_in(2);
    // L'emplacement 2, toujours chargé du PLA, est renommé PETG : l'enregistrement garde le PLA
    CHECK_FALSE(record_update(stored, *slot_to_keep(false, false, certain_slot(2, 2), 0), "PETG", 1'800'000'000));
    BootView v = agreeing(2);
    v.stored = stored;
    v.material_matches = make_record(stored, stored.slot, "PETG", stored.time) == stored; // comme step()
    CHECK_FALSE(v.material_matches);
    CHECK(boot_decision(v) == Boot::forget);
}

TEST_CASE("premier T d'une impression : repris seulement s'il est sûr, sinon déchargé") {
    CHECK(start_load(2, 2, no_slot, true, true) == StartLoad::keep); // restauré au démarrage
    CHECK(start_load(2, 2, 2, true, true) == StartLoad::keep); // gardé depuis l'impression d'avant
    CHECK(start_load(2, 1, 1, true, true) == StartLoad::unload_first); // un autre
    CHECK(start_load(2, 2, 2, true, false) == StartLoad::unload_first); // capteur de l'extrudeur vide : pas sûr
    CHECK(start_load(2, no_slot, no_slot, true, false) == StartLoad::unload_first); // inconnu vu par FINDA
    CHECK(start_load(2, no_slot, no_slot, false, true) == StartLoad::unload_first); // inconnu vu par la tête
    CHECK(start_load(2, no_slot, no_slot, false, false) == StartLoad::load); // buse vide : Prusa
    CHECK(start_load(2, no_slot, 2, false, false) == StartLoad::load); // chargement interrompu, rien vu
}

TEST_CASE("mémoire du filament : enregistrement, date gardée tant que rien ne change") {
    const Record r = pla_in(4);
    CHECK(r.slot == 4);
    CHECK(r.material[0] == 'P');
    CHECK(r.material[3] == '\0');
    CHECK(r.time == 1'700'000'000);
    CHECK(make_record(r, 4, "PLA", 1'800'000'000) == r);
    CHECK(make_record(r, 4, "PETG", 1'800'000'000).time == 1'800'000'000);
    CHECK(make_record(r, 1, "PLA", 1'800'000'000).time == 1'800'000'000);
    CHECK(make_record(r, no_slot, "PLA", 1'800'000'000) == Record {});
    // Nom trop long : coupé, toujours terminé
    const Record l = make_record(Record {}, 0, "ABCDEFGHIJKLMNOP", 1);
    CHECK(l.material.back() == '\0');
}

TEST_CASE("bobine qui convient au fichier : comme le contrôle de matière de Prusa") {
    CHECK(material_fits("PETG", "PETG"));
    CHECK_FALSE(material_fits("PETG", "PLA"));
    CHECK_FALSE(material_fits("PETG", "---")); // emplacement sans matière
    CHECK(material_fits("", "PLA")); // matière absente du fichier : pas de contrôle
    CHECK(material_fits("---", "PLA"));
}

TEST_CASE("retour du 25/11 au soir : G-code mono-outil, emplacement 3 voulu, pas l'emplacement 1 de Prusa") {
    // Emplacements 1 à 5 : PLA, PLA, PETG, ASA, PETG ; fichier PETG
    const std::array<const char *, slots> spools { "PLA", "PLA", "PETG", "ASA", "PETG" };
    const auto petg = [&](uint8_t s) { return material_fits("PETG", spools[s]); };
    CHECK(single_tool_choice(uint8_t(2), petg) == 2); // l'emplacement 3 dans la buse : gardé, pas déchargé
    CHECK(single_tool_choice(std::nullopt, petg) == 2); // buse vide : la 1re bobine de PETG, pas le PLA de l'emplacement 1
    CHECK(single_tool_choice(uint8_t(4), petg) == 4); // l'autre PETG dans la buse : gardé aussi
    CHECK(single_tool_choice(uint8_t(0), petg) == 2); // PLA dans la buse : déchargé, le PETG chargé
    CHECK(single_tool_choice(uint8_t(no_slot), petg) == 2);
    // Aucune bobine de la matière : l'emplacement 1, où Prusa et « Avant l'impression » signalent la différence
    CHECK(single_tool_choice(uint8_t(2), [&](uint8_t s) { return material_fits("PC", spools[s]); }) == 0);
    // Matière absente du fichier : le filament dans la buse, sinon l'emplacement 1 comme Prusa
    const auto any = [&](uint8_t s) { return material_fits("", spools[s]); };
    CHECK(single_tool_choice(uint8_t(3), any) == 3);
    CHECK(single_tool_choice(std::nullopt, any) == 0);
    // PLA dans le fichier et sur l'emplacement 1 : rien ne change par rapport à Prusa
    CHECK(single_tool_choice(std::nullopt, [&](uint8_t s) { return material_fits("PLA", spools[s]); }) == 0);
}

/// Le départ du profil CORE One MMU3 après un T qui garde le filament ; rend ce que chaque mouvement de E extrude
static std::vector<float> start_gcode(float extra_loading_move) {
    StartPurge s { .owed = 17, .left = short_purge_mm };
    constexpr float y = -2.5f;
    return {
        s.extrude(false, true, 84 + extra_loading_move - 15, y), // load to the nozzle
        s.extrude(false, true, 2, y), // désamorçage
        s.extrude(true, false, 5, y), // purge : X235, X145, X135, X125
        s.extrude(true, false, 36, y),
        s.extrude(true, false, 4, y),
        s.extrude(true, false, 4, y),
        s.extrude(true, false, 0, y), // essuyage
        s.extrude(false, true, -0.8f, y), // rétraction
        s.extrude(true, false, 0, 50), // départ vers la pièce
        s.extrude(false, true, 0.8f, 50),
        s.extrude(true, false, 3, 60),
    };
}

TEST_CASE("retour du 26/11 : filament gardé, la purge du MMU ramenée à celle sans MMU") {
    // E5, 12 des 36 mm, puis la suite à vide ; le désamorçage, les rétractions et l'impression ne changent pas
    CHECK(start_gcode(-52) == std::vector<float> { 17, 2, 5, 12, 0, 0, 0, -0.8f, 0, 0.8f, 3 });

    // Profil sans MMU (E5, puis 3 × E4) : déjà la ligne courte, rien n'est coupé
    StartPurge s { .owed = 17, .left = short_purge_mm };
    for (const float de : { 5.f, 4.f, 4.f, 4.f }) {
        CHECK(s.extrude(true, false, de, -2.5f) == de);
    }
    CHECK(s.extrude(true, false, 1, -2.5f) == 0);
}

TEST_CASE("PURGE-12 : le départ remet ce que le T a reculé, quel que soit extra_loading_move") {
    for (const float extra : { -64.f, -52.f, -40.f, -69.f, -75.f }) { // G1 E5, E17, E29, E0, E-6
        CHECK(start_gcode(extra) == start_gcode(-52));
    }

    // Pas de purge à la suite d'un T qui ne garde pas le filament : rien ne change
    StartPurge none;
    CHECK(none.extrude(false, true, 5, -2.5f) == 5);
    CHECK(none.extrude(true, false, 36, -2.5f) == 36);

    // Z seul, G1 F seul : pas le « load to the nozzle »
    StartPurge s { .owed = 17, .left = short_purge_mm };
    CHECK(s.extrude(false, false, 0, -2.5f) == 0);
    CHECK(s.extrude(false, true, 5, -2.5f) == 17);
    CHECK(s.extrude(false, true, 5, -2.5f) == 5); // une seule fois

    // Purge ou impression commencée sans lui : un désamorçage plus tard ne pousse pas 17 mm
    s = { .owed = 17, .left = short_purge_mm };
    s.extrude(true, false, 5, -2.5f);
    CHECK(s.extrude(false, true, 0.8f, -2.5f) == 0.8f);
    s = { .owed = 17, .left = short_purge_mm };
    s.extrude(true, false, 1, 30);
    CHECK(s.extrude(false, true, 0.8f, 30) == 0.8f);
}

TEST_CASE("mémoire du filament : chauffe du départ (28/12)") {
    StartHeat h;
    using Order = StartHeat::Order;
    // Buse vide : la consigne est posée, le T attend, pas M109
    CHECK(h.on_order(230, StartLoad::load, 0) == Order { 230, false });
    CHECK((h.wanted == 230 && !h.held));
    // Un autre filament : la buse prend sa température à lui, plus chaude ou plus froide
    CHECK(h.on_order(230, StartLoad::unload_first, 250) == Order { 250, false });
    CHECK((h.wanted == 230 && h.held));
    CHECK(h.on_order(260, StartLoad::unload_first, 215) == Order { 215, false });
    CHECK(h.wanted == 260);
    // Le même, ou une matière inconnue : comme le fichier
    CHECK(h.on_order(230, StartLoad::keep, 230) == Order { 230, true });
    CHECK(h.wanted == 0);
    CHECK(h.on_order(230, StartLoad::unload_first, 0) == Order { 230, true });
    CHECK(h.wanted == 0);
    // Palpage, attente et extinction : jamais retenus, et ils oublient une chauffe d'avant (G-code de départ refait)
    h.on_order(230, StartLoad::load, 0);
    for (const int16_t t : { 0, 100, 170 }) {
        CHECK(h.on_order(t, StartLoad::load, 0) == Order { t, true });
        CHECK(h.wanted == 0);
    }
}
