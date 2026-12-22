// La liste de la clé gardée par l'onglet Imprimer et l'accueil (file_list_od3d.cpp), avec la vraie LazyDirView ; la clé est
// celle des essais de LazyDirView (ourPosix), la machine celle de file_list_stubs/etat.hpp.
#include <catch2/catch_test_macros.hpp>

#include "ourPosix.hpp"
#include <etat.hpp>
#include <buddy/fatfs.h>
#include <file_list_od3d.hpp>
#include <perf_od3d.hpp>
#include <screen_home.hpp>

#include <array>
#include <cstdlib>
#include <cstring>
#include <string>

namespace fl = od3d::file_list;

Etat etat;
FATFS USBHFatFS;
int searched = 0; // recherches directes du dernier fichier sur la clé

void *malloc_fallible(size_t size) { return etat.tas >= size ? malloc(size) : nullptr; }
void get_LFN(char *lfn, size_t size, char *) { snprintf(lfn, size, "Nom long.bgcode"); }
bool screen_home_data_t::find_latest_gcode(char *path, int size) {
    ++searched;
    return snprintf(path, size, "/usb/LOIN.BGC") > 0;
}
namespace od3d::perf {
Usb usb;
void note(Step, uint32_t, uint32_t, const Usb &) {}
} // namespace od3d::perf

namespace {

void mount(int id) {
    etat.cle = true;
    USBHFatFS = { 3, uint16_t(id) };
}

void files(int n, int folders = 0) {
    testFiles0.clear();
    testReadError.reset();
    for (int i = 0; i < folders; ++i) {
        testFiles0.push_back({ "dossier_" + std::to_string(i), uint64_t(i + 1), true });
    }
    for (int i = 0; i < n; ++i) { // le plus récent à la fin du dossier
        testFiles0.push_back({ "Support_moteur_numero_" + std::to_string(i) + ".gcode", uint64_t(1000 + i), false });
    }
}

/// Comme la boucle de l'interface ; rend le nombre de tranches
int run(bool shown = false) {
    int n = 0;
    while (fl::step(shown)) {
        REQUIRE(++n < 1000);
        etat.ms += 10;
    }
    return n;
}

void fresh() {
    etat = {};
    etat.cle = false;
    fl::step();
    mount(USBHFatFS.id + 1);
    searched = 0;
}

} // namespace

TEST_CASE("Liste de la clé : lue par tranches, puis servie sans la clé", "[file_list]") {
    fresh();
    files(40, 2);
    CHECK(fl::state() == fl::State::reading);
    CHECK(fl::kept() == 0);
    const uint32_t before = fl::version();
    CHECK(run() == 43); // l'ouverture, puis une entrée à la fois ; l'appel de la fin rend false
    REQUIRE(fl::state() == fl::State::ready);
    CHECK(fl::version() != before);
    CHECK(fl::total() == 42);
    CHECK(fl::kept() == fl::max_kept);
    CHECK(fl::at(0)->folder);
    CHECK(std::string(fl::at(0)->display) == "dossier_1");
    CHECK(fl::at(0)->canonical == fl::at(0)->display); // un seul nom gardé
    CHECK(std::string(fl::at(2)->display) == "Support_moteur_numero_39.gcode");
    CHECK(std::string(fl::at(2)->canonical) == "Suppor~41.GCO");
    CHECK(fl::at(2)->time == 1039);
    CHECK(std::string(fl::at(23)->display) == "Support_moteur_numero_18.gcode");
    CHECK(!fl::at(24));
    CHECK(!fl::at(-1));
    CHECK(fl::find("/usb/Suppor~41.GCO")->time == 1039);
    CHECK(!fl::find("/usb/dossier_1")); // un dossier
    CHECK(!fl::find("/usb/dossier_1/Suppor~41.GCO"));
    CHECK(!fl::find("/usbx"));

    std::array<char, 64> path, name;
    CHECK(fl::latest(path, name));
    CHECK(std::string(path.data()) == "/usb/Suppor~41.GCO");
    CHECK(std::string(name.data()) == "Support_moteur_numero_39.gcode");

    testReadError = 0; // la clé n'est plus lue du tout
    CHECK(run() == 0);
    CHECK(run(true) == 0);
    CHECK(fl::kept() == 24);
}

TEST_CASE("Liste de la clé : vide n'est pas « pas lue »", "[file_list]") {
    fresh();
    files(0);
    CHECK(fl::state() == fl::State::reading);
    run();
    CHECK(fl::state() == fl::State::ready);
    CHECK(fl::total() == 0);
    std::array<char, 64> path, name;
    CHECK(!fl::latest(path, name));
    CHECK(searched == 0);
}

TEST_CASE("Liste de la clé : une erreur, puis un nouvel essai une seconde après", "[file_list]") {
    fresh();
    files(10);
    testReadError = 5;
    run();
    CHECK(fl::state() == fl::State::error);
    CHECK(fl::kept() == 0);
    const uint32_t version = fl::version();
    CHECK(run() == 0);
    etat.ms += 1000;
    run();
    CHECK(fl::state() == fl::State::error);
    CHECK(fl::version() == version); // l'écran qui l'annonce n'est pas refait
    testReadError.reset();
    etat.ms += 1000;
    run();
    CHECK(fl::state() == fl::State::ready);
    CHECK(fl::total() == 10);
}

TEST_CASE("Liste de la clé : retirée, rebranchée, une autre", "[file_list]") {
    fresh();
    files(10);
    run();
    etat.cle = false;
    CHECK(fl::state() == fl::State::no_usb);
    CHECK(!fl::at(0));
    files(3);
    mount(USBHFatFS.id + 1); // remise entre deux tours de la boucle
    CHECK(fl::state() == fl::State::reading); // jamais l'ancienne liste
    CHECK(!fl::at(0));
    run();
    CHECK(fl::total() == 3);

    // Retirée puis remise pendant la lecture
    files(10);
    ++etat.change;
    for (int i = 0; i < 5; ++i) {
        fl::step();
    }
    mount(USBHFatFS.id + 1);
    files(4);
    run();
    etat.ms += 1000;
    run();
    CHECK(fl::state() == fl::State::ready);
    CHECK(fl::total() == 4);
}

TEST_CASE("Liste de la clé : fichier reçu ou effacé", "[file_list]") {
    fresh();
    files(10);
    run();
    files(11);
    ++etat.change;
    etat.envoi = 1;
    CHECK(run() == 0); // la clé et le tas sont à l'envoi
    CHECK(fl::total() == 10); // l'ancienne reste montrée
    etat.envoi.reset();
    const uint32_t version = fl::version();
    fl::step();
    fl::step();
    files(12);
    ++etat.change; // un autre pendant la lecture : recommencée
    run();
    CHECK(fl::total() == 12);
    CHECK(fl::version() == version + 1);
}

TEST_CASE("Liste de la clé : pendant une impression, seulement si un écran l'attend", "[file_list]") {
    fresh();
    files(10);
    etat.imprime = true;
    CHECK(run() == 0);
    CHECK(fl::state() == fl::State::reading);
    int slices = 0;
    while (fl::step(true)) { // l'onglet et la boucle de l'interface l'appellent chacun leur tour
        fl::step();
        etat.ms += 10;
        REQUIRE(++slices < 100);
    }
    CHECK(fl::total() == 10);

    // Onglet fermé au milieu : la fenêtre est rendue au tas
    ++etat.change;
    fl::step(true);
    fl::step(true);
    etat.ms += 1000;
    fl::step();
    etat.imprime = false;
    run();
    CHECK(fl::total() == 10);
}

TEST_CASE("Liste de la clé : tas serré", "[file_list]") {
    std::array<char, 64> path, name;
    fresh();
    files(40);
    etat.tas = 23 * 1024; // la fenêtre de 24 entrées, puis la place d'une liste de 8 seulement
    run();
    CHECK(fl::kept() == 8);
    CHECK(fl::total() == 40);
    CHECK(fl::latest(path, name));
    CHECK(searched == 0);

    fresh();
    files(3, 12); // plus de dossiers que d'entrées gardées
    etat.tas = 23 * 1024;
    run();
    CHECK(fl::kept() == 8);
    CHECK(fl::latest(path, name));
    CHECK(searched == 1);

    fresh();
    files(40);
    etat.tas = 12 * 1024; // rien : pas de lecture sans fin, l'écran lit lui-même
    CHECK(run() == 0);
    CHECK(fl::state() == fl::State::reading);
    CHECK(fl::latest(path, name));
    CHECK(searched == 1);
    etat.tas = 60 * 1024;
    etat.ms += 1000;
    run();
    CHECK(fl::kept() == 24);
}
