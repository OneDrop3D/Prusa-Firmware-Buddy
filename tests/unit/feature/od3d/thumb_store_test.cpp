/// Vignettes gardées en flash externe (lenteurs du 08/12) : clé et validité d'un fichier
#define OD3D_THUMB_STORE_PURE
#include <gui/od3d/thumb_store_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::thumb_store;

TEST_CASE("thumb_store : la clé change avec le chemin, la date et la taille") {
    const uint32_t k = key("/usb/plaque.bgcode", 123456789, 5000);
    CHECK(k != 0);
    CHECK(k == key("/usb/plaque.bgcode", 123456789, 5000));
    CHECK(k != key("/usb/plaque2.bgcode", 123456789, 5000));
    CHECK(k != key("/usb/plaque.bgcode", 123456790, 5000)); // le même nom, remplacé sur la clé
    CHECK(k != key("/usb/plaque.bgcode", 123456789, 5001)); // renvoyé sans heure réseau
}

TEST_CASE("thumb_store : un fichier gardé n'est lu que complet, de la bonne version et de la bonne clé") {
    constexpr size_t infos = sizeof(od3d::print_info::FileInfo);
    const Footer small { .key = 42, .len = { 2500, 0 }, .info_size = infos };
    CHECK(valid(small, 42, false, infos + 2500 + sizeof(Footer)));
    CHECK_FALSE(valid(small, 43, false, infos + 2500 + sizeof(Footer)));
    CHECK_FALSE(valid(small, 42, false, infos + 1000 + sizeof(Footer)));
    CHECK_FALSE(valid(small, 42, true, infos + 2500 + sizeof(Footer)));

    const Footer big { .key = 42, .len = { 4000, 5000 } };
    CHECK(valid(big, 42, true, 9000 + sizeof(Footer)));
    CHECK_FALSE(valid(big, 42, false, 9000 + sizeof(Footer)));

    Footer other = small;
    other.info_size += 4; // FileInfo d'une autre version du firmware
    CHECK_FALSE(valid(other, 42, false, infos + 4 + 2500 + sizeof(Footer)));
    other = small;
    other.magic[3] = '3';
    CHECK_FALSE(valid(other, 42, false, infos + 2500 + sizeof(Footer)));
}
