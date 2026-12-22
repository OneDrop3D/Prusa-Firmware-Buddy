/// Vignettes gardées en flash externe (lenteurs du 08/12) : clé et validité d'un fichier
#define OD3D_THUMB_STORE_PURE
#include <gui/od3d/thumb_store_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::thumb_store;

TEST_CASE("thumb_store : la clé change avec le chemin et la date") {
    const uint32_t k = key("/usb/plaque.bgcode", 123456789);
    CHECK(k != 0);
    CHECK(k == key("/usb/plaque.bgcode", 123456789));
    CHECK(k != key("/usb/plaque2.bgcode", 123456789));
    CHECK(k != key("/usb/plaque.bgcode", 123456790)); // le même nom, remplacé sur la clé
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

// ---- Ancien chemin ----

TEST_CASE("thumb_store : la clé change avec le chemin, la date et le fond") {
    const uint32_t k = key("/usb/plaque.bgcode", 123456789, 0x22242A);
    CHECK(k != 0);
    CHECK(k == key("/usb/plaque.bgcode", 123456789, 0x22242A));
    CHECK(k != key("/usb/plaque2.bgcode", 123456789, 0x22242A)); // un autre fichier
    CHECK(k != key("/usb/plaque.bgcode", 123456790, 0x22242A)); // le même nom, remplacé sur la clé
    CHECK(k != key("/usb/plaque.bgcode", 123456789, 0x1B2A1E)); // un autre thème
}

TEST_CASE("thumb_store : un fichier n'est lu que complet, de la bonne version et de la bonne clé") {
    Header h;
    h.key = 42;
    h.image_len = 2500;
    CHECK(valid(h, 42, head_size + 2500));
    CHECK_FALSE(valid(h, 43, head_size + 2500)); // une autre vignette (collision de nom impossible, mais vérifiée)
    CHECK_FALSE(valid(h, 42, head_size + 1000)); // coupé pendant l'écriture
    CHECK_FALSE(valid(h, 42, head_size + 3000));

    Header empty;
    empty.key = 42;
    CHECK(valid(empty, 42, head_size)); // sans vignette : l'icône, sans relire la clé

    Header old = h;
    old.info_size = sizeof(od3d::print_info::FileInfo) + 2; // FileInfo d'une autre version du firmware
    CHECK_FALSE(valid(old, 42, head_size + 2500));

    Header other = h;
    other.magic = { 'X', 'D', 'V', '1' };
    CHECK_FALSE(valid(other, 42, head_size + 2500));
}

TEST_CASE("thumb_store : la longueur de l'image est au même endroit que là où save() la réécrit") {
    // save() écrit l'en-tête avec image_len = 0, l'image, puis réécrit image_len à son offset
    static_assert(offsetof(Header, image_len) == 12);
    CHECK(sizeof(Header) == 16);
}

TEST_CASE("thumb_store : clé d'une grande vignette, épinglée par l'écran Impression (T114)") {
    const uint32_t big = 0x1234, other = 0x5678, pinned_key = 77, memo_key = 88;
    // Épinglée : même pendant l'impression (aucun stat), et avant la dernière clé mémorisée
    CHECK(key_from(big, big, pinned_key, 0, 0, false) == KeyFrom::pinned);
    CHECK(key_from(big, big, pinned_key, big, memo_key, true) == KeyFrom::pinned);
    // Mémorisée : sans la clé USB aussi
    CHECK(key_from(big, other, pinned_key, big, memo_key, false) == KeyFrom::memo);
    // Calculée (stat) seulement si la clé USB est libre ; rien sinon
    CHECK(key_from(big, 0, 0, 0, 0, true) == KeyFrom::usb);
    CHECK(key_from(big, 0, 0, 0, 0, false) == KeyFrom::none);
    // L'épingle d'un autre fichier (ou d'une autre taille, d'un autre thème) ne sert pas
    CHECK(key_from(big, other, pinned_key, 0, 0, false) == KeyFrom::none);
    // Une épingle ou une mémoire effacée (clé 0) ne sert pas
    CHECK(key_from(big, big, 0, big, 0, false) == KeyFrom::none);
}
