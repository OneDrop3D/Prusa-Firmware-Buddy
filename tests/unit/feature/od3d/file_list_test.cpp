// La liste de la clé gardée par l'onglet Imprimer et l'accueil (file_list_od3d.cpp), avec la vraie LazyDirView ; la clé est
// celle des essais de LazyDirView (ourPosix), la machine celle de file_list_stubs/etat.hpp.
#include <catch2/catch_test_macros.hpp>

#include "ourPosix.hpp"
#include <etat.hpp>
#include <buddy/fatfs.h>
#include <file_list_od3d.hpp>
#include <folder_page_od3d.hpp>
#include <perf_od3d.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace fl = od3d::file_list;

Etat etat;
FATFS USBHFatFS;

void *malloc_fallible(size_t size) { return etat.tas >= size ? malloc(size) : nullptr; }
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

/// Un tour de thumb_prep::gui_step(), et la tranche de sa tâche de fond ; false : rien à lire
bool turn() {
    etat.ms += 10;
    fl::collect();
    if (!fl::next(etat.imprime)) {
        return false;
    }
    fl::slice();
    return true;
}

/// Tout ce qu'il y a à lire ; rend le nombre de tranches
int run() {
    int n = 0;
    while (turn()) {
        REQUIRE(++n < 10000);
    }
    return n;
}

void fresh() {
    const uint32_t ms = etat.ms;
    etat = {};
    etat.ms = ms + 1000; // l'heure ne recule jamais (ordre des essais au hasard), et plus aucun écran n'attend
    fl::page.drop();
    etat.cle = false;
    run();
    mount(USBHFatFS.id + 1);
}

} // namespace

TEST_CASE("Liste de la clé : lue par tranches, puis servie sans la clé", "[file_list]") {
    fresh();
    files(40, 2);
    CHECK(fl::state() == fl::State::reading);
    CHECK(fl::kept() == 0);
    const uint32_t before = fl::version();
    CHECK(run() == 43); // une entrée à la fois, et la fin du dossier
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
        CHECK(turn());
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
    turn();
    turn();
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
    int slices = 0, pauses = 0;
    while (fl::state() == fl::State::reading) {
        fl::want();
        turn() ? ++slices : ++pauses;
        REQUIRE(slices + pauses < 200);
    }
    CHECK(fl::total() == 10);
    CHECK(pauses >= slices); // la même tâche lit le G-code d'avance

    // Onglet fermé au milieu : la fenêtre est rendue, la lecture s'arrête
    ++etat.change;
    fl::want();
    etat.ms += 100;
    CHECK(turn());
    etat.ms += 1000;
    CHECK(run() == 0);
    etat.imprime = false;
    run();
    CHECK(fl::total() == 10);
}

TEST_CASE("Liste de la clé : tas serré", "[file_list]") {
    std::array<char, 64> path, name;
    for (const int kb : { 26, 20, 15, 11 }) {
        CAPTURE(kb);
        fresh();
        files(40);
        etat.tas = kb * 1024;
        run();
        CHECK(fl::kept() == 8);
        CHECK(fl::total() == 40);
        CHECK(fl::latest(path, name));
        CHECK(std::string(name.data()) == "Support_moteur_numero_39.gcode");

        fresh();
        files(3, 12); // plus de dossiers que d'entrées gardées : le dernier fichier l'est aussi
        etat.tas = kb * 1024;
        run();
        CHECK(fl::kept() == 8);
        CHECK(fl::at(7)->folder);
        CHECK(!fl::at(8));
        CHECK(fl::latest(path, name));
        CHECK(std::string(name.data()) == "Support_moteur_numero_2.gcode");
        CHECK(fl::find(path.data())->time == 1002);
    }

    fresh();
    files(40);
    etat.tas = 9 * 1024; // rien : pas de lecture sans fin
    CHECK(run() == 0);
    CHECK(fl::state() == fl::State::reading);
    CHECK(!fl::latest(path, name));
    etat.tas = 60 * 1024;
    etat.ms += 1000;
    run();
    CHECK(fl::kept() == 24);
}

TEST_CASE("Liste de la clé : la fenêtre donnée à la tâche de fond n'est plus à l'interface", "[file_list]") {
    fresh();
    files(10);
    run();
    od3d::FolderPage p;
    p.open("/usb/DOSSIER", false);
    CHECK(p.state() == od3d::FolderPage::State::reading);
    REQUIRE(fl::page.busy());
    CHECK(!fl::page.window());
    fl::collect();
    REQUIRE(fl::next(false)); // à la tâche de fond
    od3d::FolderPage::release(); // l'écran se ferme pendant la tranche : la fenêtre attend sa fin
    CHECK(fl::page.busy());
    p.open("/usb/AUTRE", false);
    CHECK(p.state() == od3d::FolderPage::State::reading);
    fl::slice();
    fl::collect();
    CHECK(!fl::page.busy());
    CHECK(p.state() == od3d::FolderPage::State::reading); // l'autre dossier commence
    run();
    CHECK(p.state() == od3d::FolderPage::State::ready);
    CHECK(p.total() == 11);

    // Un départ, une pause : rien n'est pris tant que la clé est à l'impression, puis le dossier se lit
    fl::suspend();
    p.open("/usb/DOSSIER", false);
    CHECK(p.state() == od3d::FolderPage::State::reading);
    CHECK(!fl::busy());
    fl::suspend();
    CHECK(p.state() == od3d::FolderPage::State::reading);
    CHECK(!fl::busy());
    turn();
    CHECK(p.state() == od3d::FolderPage::State::reading);
    CHECK(fl::busy());
    run();
    CHECK(p.state() == od3d::FolderPage::State::ready);
    od3d::FolderPage::release();

    // Un envoi : le dossier que l'on ouvre se lit quand même ; la racine attend la fin
    etat.envoi = 1;
    ++etat.change; // le fichier qui arrive
    const uint32_t version = fl::version();
    p.open("/usb/DOSSIER", false);
    for (int i = 0; p.state() == od3d::FolderPage::State::reading; ++i) {
        REQUIRE(i < 200);
        turn();
    }
    CHECK(p.state() == od3d::FolderPage::State::ready);
    CHECK(p.total() == 11);
    REQUIRE(fl::page.window());
    CHECK(fl::page.window()->WindowSize() == 8); // la petite fenêtre : le tas est au réseau
    CHECK(fl::version() == version);
    // La liste d'avant l'envoi : ses dates ne sont plus sûres, ses noms si
    const auto old = fl::at(0);
    REQUIRE(old);
    const std::string old_path = std::string("/usb/") + old->canonical;
    CHECK(!fl::fresh());
    CHECK(!fl::find(old_path.c_str()));
    REQUIRE(fl::find(old_path.c_str(), true));
    CHECK(std::string(fl::find(old_path.c_str(), true)->display) == old->display);
    // Moins de 16 Ko laissés : rien n'est pris
    od3d::FolderPage::release();
    etat.tas = 17 * 1024;
    p.open("/usb/AUTRE", false);
    CHECK(p.state() == od3d::FolderPage::State::reading);
    CHECK(!fl::page.busy());
    CHECK(!turn());
    etat.tas = 60 * 1024;
    etat.envoi.reset();
    CHECK(p.state() == od3d::FolderPage::State::reading);
    run();
    CHECK(p.state() == od3d::FolderPage::State::ready);
    CHECK(fl::version() != version); // relue
    CHECK(fl::fresh());
    CHECK(!fl::busy());
    od3d::FolderPage::release();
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
        CHECK(p.page().display_name_at(0).first == before); // la page montrée ne change pas
        REQUIRE(fl::page.busy());
        turn();
        REQUIRE(++slices < 10000);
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

FolderPage::State opened(FolderPage &p, const char *dir, bool reuse = false) {
    p.open(dir, reuse);
    FolderPage::State state;
    for (int i = 0; (state = p.state()) == FolderPage::State::reading; ++i) {
        REQUIRE(i < 1000);
        turn();
    }
    return state;
}

} // namespace

TEST_CASE("Page de la grille : partout dans le dossier, avec et sans tas", "[file_list]") {
    std::srand(7);
    for (const char *dir : { "/usb", "/usb/DOSSIER" }) {
        for (const size_t heap : { 60, 36, 15, 11 }) { // fenêtre et liste de 24, fenêtre de 8 et liste de 24, liste et fenêtre de 8
            for (const int n : { 0, 1, 3, 4, 5, 9, 24, 25, 40, 200 }) {
                CAPTURE(dir, heap, n);
                fresh();
                files(n, n / 10);
                etat.tas = heap * 1024;
                run();
                const auto all = sorted();
                FolderPage p;
                REQUIRE(opened(p, dir) == FolderPage::State::ready);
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
    p.open("/usb", false);
    REQUIRE(p.state() == FolderPage::State::ready);
    for (int at = 0; at <= 20; at += 2) {
        CHECK(go(p, at, all) == 0);
    }
    CHECK(!p.show(22)); // au-delà : la suite se lit, et rate ici
    run();
    CHECK(p.failed());
    CHECK(p.page().display_name_at(0).first == all.at(21)); // la page reste
    testReadError.reset();
    CHECK(go(p, 22, all) == 42); // une lecture du dossier, pas deux
    CHECK(go(p, 38, all) == 0);
    CHECK(go(p, 16, all) == 0);

    // Retour d'« Avant l'impression » : la fenêtre sert encore
    testReadError = 0;
    p.open("/usb", true);
    CHECK(p.state() == FolderPage::State::ready);
    CHECK(go(p, 30, all) == 0);
    testReadError.reset();
    FolderPage::release();
}

TEST_CASE("Page de la grille : sous-dossier, erreurs et clé retirée", "[file_list]") {
    fresh();
    files(10);
    FolderPage p;
    testReadError = 4;
    CHECK(opened(p, "/usb/DOSSIER", false) == FolderPage::State::unreadable);
    CHECK(opened(p, "/usb", false) == FolderPage::State::unreadable);
    testReadError.reset();
    etat.ms += 1000;
    REQUIRE(opened(p, "/usb/DOSSIER", false) == FolderPage::State::ready);
    CHECK(p.total() == 11);
    mount(USBHFatFS.id + 1);
    files(3);
    REQUIRE(opened(p, "/usb/DOSSIER", true) == FolderPage::State::ready); // une autre clé : relu
    CHECK(p.total() == 4);
    etat.cle = false;
    CHECK(opened(p, "/usb", false) == FolderPage::State::ready);
    CHECK(p.total() == 1);
    FolderPage::release();
}
