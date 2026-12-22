/// metadata_max de la W25X (littlefs_flash_device.hpp) passé de 4096 à 1024 : /system déjà écrit reste lisible, dans les deux
/// sens, et une écriture ne tient plus la mémoire externe des secondes
#include "littlefs_sim.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdio>

namespace {

std::vector<uint8_t> content(int file, int pass) {
    std::vector<uint8_t> bytes((file * 37 + pass * 501) % (file % 3 ? 480 : 9000)); // petits (dans le journal) et grands
    for (size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = uint8_t((file * 131 + pass * 17 + i * 31) >> 3);
    }
    return bytes;
}

bool put(LfsSim &sim, const char *path, const std::vector<uint8_t> &bytes) {
    lfs_file_t f;
    return lfs_file_open(&sim.lfs, &f, path, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC) == 0
        && lfs_file_write(&sim.lfs, &f, bytes.data(), bytes.size()) == lfs_ssize_t(bytes.size()) && lfs_file_close(&sim.lfs, &f) == 0;
}

} // namespace

TEST_CASE("littlefs : /system passe de metadata_max 4096 à 1024 et revient, sans rien perdre") {
    LfsSim sim(4096);
    lfs_mkdir(&sim.lfs, "/a");
    int wrong = 0;
    for (int pass = 0; pass < 4; ++pass) {
        for (int i = 0; i < 200; ++i) {
            char path[16];
            snprintf(path, sizeof(path), "/a/f%d", i);
            REQUIRE(put(sim, path, content(i, pass)));
            if (pass == 1 && i == 100) {
                REQUIRE(sim.remount(1024) == 0); // mise à jour
            } else if (pass == 3 && i == 50) {
                REQUIRE(sim.remount(4096) == 0); // retour à l'ancienne version
            }
        }
        for (int i = 0; i < 200; ++i) {
            char path[16];
            snprintf(path, sizeof(path), "/a/f%d", i);
            lfs_file_t f;
            std::vector<uint8_t> got(9000);
            REQUIRE(lfs_file_open(&sim.lfs, &f, path, LFS_O_RDONLY) == 0);
            got.resize(std::max<lfs_ssize_t>(lfs_file_read(&sim.lfs, &f, got.data(), got.size()), 0));
            lfs_file_close(&sim.lfs, &f);
            wrong += got != content(i, pass);
        }
        CHECK(wrong == 0);
    }
}

TEST_CASE("littlefs : la pire écriture dans un dossier de 96 fichiers") {
    const auto worst = [](lfs_size_t metadata_max) {
        LfsSim sim(metadata_max);
        lfs_mkdir(&sim.lfs, "/a");
        long worst = 0;
        for (int i = 0; i < 300; ++i) {
            char path[32];
            if (i >= 96) {
                snprintf(path, sizeof(path), "/a/%016d", i - 96);
                lfs_remove(&sim.lfs, path);
            }
            snprintf(path, sizeof(path), "/a/%016d", i);
            sim.reads = 0;
            REQUIRE(put(sim, path, std::vector<uint8_t>(2700)));
            worst = std::max(worst, sim.reads);
        }
        return worst;
    };
    CHECK(worst(4096) > 50'000); // le défaut : si ceci tombe, la LittleFS a changé et 1024 n'a plus de raison d'être
    CHECK(worst(1024) < 15'000);
}
