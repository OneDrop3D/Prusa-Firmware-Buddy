// La liste de la clé gardée par l'onglet Imprimer et l'accueil (file_list_od3d.cpp), avec la vraie LazyDirView ; la clé est
// celle des essais de LazyDirView (ourPosix), la machine celle de file_list_stubs/etat.hpp.
#include <catch2/catch_test_macros.hpp>

#include "ourPosix.hpp"
#include <etat.hpp>
#include <buddy/fatfs.h>
#include <file_list_od3d.hpp>
#include <folder_page_od3d.hpp>
#include <perf_od3d.hpp>
#include <screen_home.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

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

// ---- La page de la grille (folder_page_od3d.cpp) : à chaque place, les mêmes entrées que le dossier trié en entier ----

namespace {

using od3d::FolderPage;

/// Le dossier trié, « .. » en tête
std::vector<std::string> sorted() {
    static LazyDirView<250> all;
    all.ChangeDirectory("/usb", FileSort::SortPolicy::BY_CRMOD_DATETIME);
    std::vector<std::string> out;
    for (int i = 0; i < all.VisibleFilesCount(); ++i) {
        out.push_back(all.display_name_at(i).first);
    }
    return out;
}

/// La page va sur wanted, et montre les bonnes entrées ; rend le nombre de tranches lues
int go(FolderPage &p, int wanted, const std::vector<std::string> &all) {
    const std::string before = p.page().display_name_at(0).first;
    int slices = 0;
    while (!p.show(wanted)) {
        REQUIRE(p.busy());
        CHECK(p.page().display_name_at(0).first == before); // la page montrée ne change pas
        FolderPage::Step step;
        while ((step = p.read()) == FolderPage::Step::more) {
            REQUIRE(++slices < 10000);
        }
        REQUIRE(step == FolderPage::Step::done);
    }
    REQUIRE(p.total() == int(all.size()));
    const int start = p.page().window_offset();
    REQUIRE(start <= wanted);
    REQUIRE(start + p.page().VisibleFilesCount() >= std::min(wanted + 4, int(all.size()) - 1));
    for (int i = 0; i < p.page().VisibleFilesCount(); ++i) {
        REQUIRE(p.page().display_name_at(i).first == all.at(start + 1 + i));
        if (start + i >= 0) {
            REQUIRE(std::string(p.entry(start + i)->display.s) == all.at(start + 1 + i));
        }
    }
    return slices;
}

} // namespace

TEST_CASE("Page de la grille : partout dans le dossier, avec et sans tas", "[file_list]") {
    std::srand(7);
    for (const char *dir : { "/usb", "/usb/DOSSIER" }) {
        for (const size_t heap : { 60, 27, 23, 12 }) { // fenêtre de 24, liste de 8 et fenêtre de 8, liste de 8 seule, rien
            for (const int n : { 0, 1, 3, 4, 5, 9, 24, 25, 40, 200 }) {
                CAPTURE(dir, heap, n);
                fresh();
                files(n, n / 10);
                etat.tas = heap * 1024;
                run();
                const auto all = sorted();
                FolderPage p;
                auto state = p.open(dir, false);
                while (state == FolderPage::State::reading && p.busy()) {
                    if (p.read() == FolderPage::Step::done) {
                        state = FolderPage::State::ready;
                    }
                }
                REQUIRE(state == FolderPage::State::ready);
                const int last = std::max(int(all.size()) - 2, -1);
                int at = std::string(dir) == "/usb" && n ? 0 : -1;
                go(p, at, all);
                for (int i = 0; i < 40; ++i) {
                    at = i % 8 == 7 ? std::rand() % (last + 2) - 1 : std::clamp(at + (std::rand() % 3 - 1) * 2, -1, last);
                    go(p, at, all);
                }
                FolderPage::release();
            }
        }
    }
}

TEST_CASE("Page de la grille : ce qui ne lit pas la clé", "[file_list]") {
    fresh();
    files(40);
    run();
    const auto all = sorted();
    FolderPage p;
    testReadError = 0; // toute lecture échouerait
    REQUIRE(p.open("/usb", false) == FolderPage::State::ready);
    for (int at = 0; at <= 20; at += 2) {
        CHECK(go(p, at, all) == 0);
    }
    CHECK(!p.show(22)); // au-delà : la suite se lit, et rate ici
    CHECK(p.read() == FolderPage::Step::error);
    CHECK(!p.busy());
    CHECK(p.page().display_name_at(0).first == all.at(21)); // la page reste
    testReadError.reset();
    CHECK(go(p, 22, all) == 40); // une lecture du dossier, pas deux
    CHECK(go(p, 38, all) == 0);
    CHECK(go(p, 16, all) == 0);

    // Retour d'« Avant l'impression » : la fenêtre sert encore ; après un envoi, non
    testReadError = 0;
    CHECK(p.open("/usb", true) == FolderPage::State::ready);
    CHECK(go(p, 30, all) == 0);
    testReadError.reset();
    FolderPage::release();
}

TEST_CASE("Page de la grille : sous-dossier, erreurs et clé retirée", "[file_list]") {
    fresh();
    files(10);
    FolderPage p;
    testReadError = 4;
    CHECK(p.open("/usb/DOSSIER", false) == FolderPage::State::unreadable);
    CHECK(p.open("/usb", false) == FolderPage::State::unreadable);
    etat.tas = 12 * 1024;
    CHECK(p.open("/usb/DOSSIER", false) == FolderPage::State::unreadable);
    etat.tas = 60 * 1024;
    testReadError.reset();
    REQUIRE(p.open("/usb/DOSSIER", false) == FolderPage::State::ready);
    CHECK(p.total() == 11);
    mount(USBHFatFS.id + 1);
    files(3);
    REQUIRE(p.open("/usb/DOSSIER", true) == FolderPage::State::ready); // une autre clé : relu
    CHECK(p.total() == 4);
    etat.cle = false;
    CHECK(p.open("/usb", false) == FolderPage::State::ready);
    CHECK(p.total() == 1);
    FolderPage::release();
}
