/// OneDrop3D (08/12) : nos réglages dans un fichier (feature/od3d/file_journal_od3d.hpp) — migration depuis l'EEPROM
/// par le mécanisme de Prusa, relecture après un redémarrage, fichier abîmé ou absent, réinitialisation
#include <catch2/catch_test_macros.hpp>
#include "dummy_eeprom_chip.h"
#include <journal/backend.hpp>
#include <journal/store.hpp>
#include <feature/od3d/file_journal_od3d.hpp>
#include <lfs.h>

#include <cstdio>
#include <cstring>
#include <new>
#include <string>
#include <unistd.h>
#include <vector>

using namespace journal;
namespace fj = od3d::file_journal;

namespace {

// TEST-6 : ctest lance chaque cas dans son processus, au même endroit et en même temps : un fichier chacun
struct TestFile {
    std::string name = "od3d_file_journal_test_" + std::to_string(getpid()) + ".bin";
    ~TestFile() { std::remove(name.c_str()); }
} const test_file;
const char *const test_path = test_file.name.c_str();
constexpr uint16_t file_size = 4096;
constexpr uint16_t eeprom_size = 2048;
constexpr ItemFlags flag = 1;

fj::FileStorage &file() {
    static fj::FileStorage instance { test_path };
    return instance;
}
configuration_store::Storage &file_storage() {
    return file();
}
Backend &file_backend() {
    return backend_instance<0, file_size, file_storage>();
}
Backend &eeprom_backend() {
    return backend_instance<0, eeprom_size, get_eeprom_chip>();
}

/// Comme un redémarrage : les journaux repartent de zéro, l'EEPROM et le fichier restent
void reboot() {
    file().close();
    new (&file_backend()) Backend(0, file_size, file_storage());
    new (&eeprom_backend()) Backend(0, eeprom_size, get_eeprom_chip());
}

struct NoDeprecated : DeprecatedStoreConfig<Backend> {};
inline constexpr std::span<const Backend::MigrationFunction> no_migrations {};

/// Le fichier : nos éléments (mêmes noms, donc mêmes identifiants, que dans l'EEPROM)
struct FileConfig : CurrentStoreConfig<Backend, file_backend> {
    StoreItem<uint8_t, 0, flag, hash("OD3D Theme")> theme;
    StoreItemArray<uint16_t, uint16_t(0), flag, hash("OD3D Nozzle Expansion"), 4, 4> expansion;
    StoreItem<uint8_t, 0, flag, hash("OD3D Heat Soak Off")> heat_soak;
};
using FileStore = Store<FileConfig, NoDeprecated, no_migrations>;

/// L'EEPROM avant la mise à jour : un élément de Prusa et deux des nôtres
struct OldEepromConfig : CurrentStoreConfig<Backend, eeprom_backend> {
    StoreItem<bool, true, flag, hash("Verify Gcode")> verify;
    StoreItem<uint8_t, 0, flag, hash("OD3D Theme")> theme;
    StoreItemArray<uint16_t, uint16_t(0), flag, hash("OD3D Nozzle Expansion"), 4, 4> expansion;
};
using OldEeprom = Store<OldEepromConfig, NoDeprecated, no_migrations>;

/// L'EEPROM après : l'élément de Prusa, et la migration (comme migrations.hpp, la RAM de migration_target)
FileStore *migration_target = nullptr;
void migrate(Backend &eeprom) {
    fj::copy_from(eeprom, *migration_target);
}
constexpr uint16_t expansion_id = hash("OD3D Nozzle Expansion");
constexpr uint16_t moved_ids[] { hash("OD3D Theme"), expansion_id, expansion_id + 1, expansion_id + 2, expansion_id + 3 };
inline constexpr Backend::MigrationFunction migrations[] { { migrate, moved_ids } };
inline constexpr std::span<const Backend::MigrationFunction> migrations_span { migrations };
struct NewEepromConfig : CurrentStoreConfig<Backend, eeprom_backend> {
    StoreItem<bool, true, flag, hash("Verify Gcode")> verify;
};
using NewEeprom = Store<NewEepromConfig, NoDeprecated, migrations_span>;

void fresh_start() {
    eeprom_chip.clear();
    std::remove(test_path);
    reboot();
}

} // namespace

TEST_CASE("od3d::file_journal : migration de l'EEPROM, puis relecture du fichier après un redémarrage") {
    fresh_start();
    {
        OldEeprom old {};
        old.init();
        old.load_all();
        old.verify.set(false);
        old.theme.set(7);
        old.expansion.set(2, 555);
    }

    // 1er démarrage de la nouvelle version : la migration de Prusa remplit la RAM, open() écrit le fichier
    reboot();
    FileStore boot1 {};
    migration_target = &boot1;
    NewEeprom eeprom {};
    eeprom.init();
    eeprom.load_all();
    CHECK(eeprom.verify.get() == false); // l'élément de Prusa n'a pas bougé
    CHECK(boot1.theme.get() == 7);
    CHECK(boot1.expansion.get(2) == 555);
    fj::open(boot1, file(), true);

    // 2e démarrage : l'EEPROM ne les a plus (banque compactée), le fichier les rend
    reboot();
    FileStore not_migrated {};
    migration_target = &not_migrated;
    NewEeprom eeprom2 {};
    eeprom2.init();
    eeprom2.load_all();
    CHECK(eeprom2.verify.get() == false);
    CHECK(not_migrated.theme.get() == 0);
    FileStore boot2 {};
    fj::open(boot2, file(), false);
    CHECK(boot2.theme.get() == 7);
    CHECK(boot2.expansion.get(2) == 555);
    CHECK(boot2.expansion.get(0) == 0);

    // Une écriture tient après un redémarrage, les autres valeurs aussi
    boot2.heat_soak.set(3);
    boot2.theme.set(9);
    reboot();
    FileStore boot3 {};
    fj::open(boot3, file(), false);
    CHECK(boot3.heat_soak.get() == 3);
    CHECK(boot3.theme.get() == 9);
    CHECK(boot3.expansion.get(2) == 555);
}

/// Le même fichier lu par une version au tableau plus long (26/12 : huit pentes de buse au lieu de quatre)
struct LongerConfig : CurrentStoreConfig<Backend, file_backend> {
    StoreItem<uint8_t, 0, flag, hash("OD3D Theme")> theme;
    StoreItemArray<uint16_t, uint16_t(0), flag, hash("OD3D Nozzle Expansion"), 8, 8> expansion;
};

TEST_CASE("od3d::file_journal : un tableau allongé garde ses anciennes cases, et la version d'avant relit les siennes") {
    fresh_start();
    {
        FileStore before {};
        fj::open(before, file(), false);
        before.expansion.set(1, 410);
        before.expansion.set(3, 555);
    }
    reboot();
    {
        Store<LongerConfig, NoDeprecated, no_migrations> after {};
        fj::open(after, file(), false);
        CHECK(after.expansion.get(1) == 410);
        CHECK(after.expansion.get(3) == 555);
        CHECK(after.expansion.get(5) == 0);
        after.expansion.set(5, 430);
    }
    reboot();
    FileStore back {};
    fj::open(back, file(), false);
    CHECK(back.expansion.get(1) == 410);
    CHECK(back.expansion.get(3) == 555);
}

TEST_CASE("od3d::file_journal : beaucoup d'écritures (changements de banque) sans rien perdre") {
    fresh_start();
    FileStore s {};
    fj::open(s, file(), false);
    for (uint16_t i = 0; i < 2000; ++i) {
        s.expansion.set(i % 4, i);
        s.theme.set(uint8_t(i));
    }
    reboot();
    FileStore r {};
    fj::open(r, file(), false);
    CHECK(r.theme.get() == uint8_t(1999));
    CHECK(r.expansion.get(3) == 1999);
    CHECK(r.expansion.get(0) == 1996);
}

TEST_CASE("od3d::file_journal : fichier absent ou abîmé, valeurs par défaut et fichier refait") {
    fresh_start();
    SECTION("absent") {
        FileStore s {};
        fj::open(s, file(), false);
        CHECK(s.theme.get() == 0);
    }
    SECTION("abîmé") {
        std::vector<unsigned char> garbage(file_size);
        for (size_t i = 0; i < garbage.size(); ++i) {
            garbage[i] = static_cast<unsigned char>((i * 37 + 11) ^ (i >> 3));
        }
        FILE *f = std::fopen(test_path, "wb");
        REQUIRE(f);
        std::fwrite(garbage.data(), 1, garbage.size(), f);
        std::fclose(f);
        reboot();
        FileStore s {};
        fj::open(s, file(), false);
        CHECK(s.theme.get() == 0);
        CHECK(s.expansion.get(1) == 0);
    }
    // Le fichier refait reçoit les écritures suivantes
    reboot();
    FileStore a {};
    fj::open(a, file(), false);
    a.theme.set(5);
    reboot();
    FileStore b {};
    fj::open(b, file(), false);
    CHECK(b.theme.get() == 5);
}

TEST_CASE("od3d::file_journal : réinitialisation d'usine, seuls les éléments gardés restent") {
    fresh_start();
    FileStore s {};
    fj::open(s, file(), false);
    s.theme.set(4);
    s.heat_soak.set(1);
    SECTION("rien de gardé") {
        fj::reset(s, file(), flag);
        reboot();
        FileStore r {};
        fj::open(r, file(), false);
        CHECK(r.theme.get() == 0);
        CHECK(r.heat_soak.get() == 0);
    }
    SECTION("tout gardé") {
        fj::reset(s, file(), 0);
        reboot();
        FileStore r {};
        fj::open(r, file(), false);
        CHECK(r.theme.get() == 4);
        CHECK(r.heat_soak.get() == 1);
    }
}

// BASE-1 : la réinitialisation se fait après un redémarrage (écran d'erreur), dans un magasin tout neuf
TEST_CASE("od3d::file_journal : réinitialisation après un redémarrage, le fichier relu d'abord garde ce qu'il faut") {
    fresh_start();
    {
        FileStore before {};
        fj::open(before, file(), false);
        before.theme.set(4);
        before.expansion.set(2, 555);
    }
    reboot();
    FileStore s {};
    fj::open(s, file(), false); // od3d::store::init() de init_error_screen()
    fj::reset(s, file(), 0);
    reboot();
    FileStore r {};
    fj::open(r, file(), false);
    CHECK(r.theme.get() == 4);
    CHECK(r.expansion.get(2) == 555);
}

// ---- IMP-501 : effacements de la flash par écriture, sur une LittleFS en RAM réglée comme celle de la W25X ----
// (littlefs_flash_device.hpp : lecture et programmation à l'octet, blocs de 4096, cache de 512, lookahead de 16)

namespace {

namespace ram_flash {
    constexpr lfs_size_t block_size = 4096;
    constexpr lfs_size_t block_count = 64;
    std::vector<uint8_t> memory(block_size * block_count, 0xff);
    unsigned erases = 0;
    uint8_t read_buffer[512], prog_buffer[512], lookahead_buffer[16];

    int read(const lfs_config *, lfs_block_t block, lfs_off_t off, void *buffer, lfs_size_t size) {
        std::memcpy(buffer, &memory[block * block_size + off], size);
        return 0;
    }
    int prog(const lfs_config *, lfs_block_t block, lfs_off_t off, const void *buffer, lfs_size_t size) {
        std::memcpy(&memory[block * block_size + off], buffer, size);
        return 0;
    }
    int erase(const lfs_config *, lfs_block_t block) {
        std::memset(&memory[block * block_size], 0xff, block_size);
        ++erases;
        return 0;
    }
    int sync(const lfs_config *) {
        return 0;
    }

    lfs_t fs;
    lfs_file_t file;

    /// Flash vierge, LittleFS formatée et montée
    void format() {
        static lfs_config config;
        config = {};
        config.read = read;
        config.prog = prog;
        config.erase = erase;
        config.sync = sync;
        config.read_size = 1;
        config.prog_size = 1;
        config.block_size = block_size;
        config.block_count = block_count;
        config.block_cycles = 500;
        config.cache_size = sizeof(read_buffer);
        config.lookahead_size = sizeof(lookahead_buffer);
        config.read_buffer = read_buffer;
        config.prog_buffer = prog_buffer;
        config.lookahead_buffer = lookahead_buffer;
        config.metadata_max = block_size;
        std::fill(memory.begin(), memory.end(), 0xff);
        REQUIRE(lfs_format(&fs, &config) == 0);
        REQUIRE(lfs_mount(&fs, &config) == 0);
        erases = 0;
    }
} // namespace ram_flash

/// Comme filesystem_littlefs_posix.cpp : chaque appel POSIX passe tel quel à LittleFS (un seul fichier ouvert)
struct LfsFile {
    static int open(const char *path) {
        return lfs_file_open(&ram_flash::fs, &ram_flash::file, path, LFS_O_RDWR | LFS_O_CREAT) < 0 ? -1 : 0;
    }
    static bool seek(int, size_t address) {
        return lfs_file_seek(&ram_flash::fs, &ram_flash::file, lfs_soff_t(address), LFS_SEEK_SET) == lfs_soff_t(address);
    }
    static ssize_t read(int, void *data, size_t size) {
        return lfs_file_read(&ram_flash::fs, &ram_flash::file, data, lfs_size_t(size));
    }
    static ssize_t write(int, const void *data, size_t size) {
        return lfs_file_write(&ram_flash::fs, &ram_flash::file, data, lfs_size_t(size));
    }
    static void close(int) {
        lfs_file_close(&ram_flash::fs, &ram_flash::file);
    }
    static void unlink(const char *path) {
        lfs_remove(&ram_flash::fs, path);
    }
};

using BufferedLfs = fj::BasicFileStorage<LfsFile>; // aujourd'hui
using DirectLfs = fj::BasicFileStorage<LfsFile, 0>; // avant IMP-501 : chaque morceau écrit tout de suite

configuration_store::Storage *lfs_storage_in_use = nullptr;
configuration_store::Storage &lfs_storage() {
    return *lfs_storage_in_use;
}
Backend &lfs_backend() {
    return backend_instance<0, file_size, lfs_storage>();
}
struct LfsConfig : CurrentStoreConfig<Backend, lfs_backend> {
    StoreItem<uint8_t, 0, flag, hash("OD3D Theme")> theme;
    StoreItemArray<uint16_t, uint16_t(0), flag, hash("OD3D Nozzle Expansion"), 4, 4> expansion;
    StoreItem<uint8_t, 0, flag, hash("OD3D Heat Soak Off")> heat_soak;
};
using LfsStore = Store<LfsConfig, NoDeprecated, no_migrations>;

struct Erases {
    unsigned per_set_x10; ///< effacements moyens d'un set() seul, × 10
    unsigned transaction; ///< effacements d'une transaction de 14 écritures (fin d'une série de calibration)
};

/// Fichier créé, puis 40 set() seuls et une transaction de 14 : effacements comptés ; les valeurs relues après un
/// redémarrage doivent être les dernières écrites
template <class Storage>
Erases count_erases() {
    ram_flash::format();
    Storage storage { "od3d_reglages.bin" };
    lfs_storage_in_use = &storage;
    new (&lfs_backend()) Backend(0, file_size, lfs_storage());
    Erases out {};
    {
        LfsStore s {};
        fj::open(s, storage, false);
        ram_flash::erases = 0;
        constexpr unsigned sets = 40;
        for (unsigned i = 1; i <= sets; ++i) {
            s.theme.set(uint8_t(i));
        }
        out.per_set_x10 = ram_flash::erases * 10 / sets;
        ram_flash::erases = 0;
        {
            auto transaction = s.get_backend().transaction_guard();
            for (uint16_t i = 0; i < 14; ++i) {
                s.expansion.set(i % 4, uint16_t(100 + i));
            }
        }
        out.transaction = ram_flash::erases;
        s.heat_soak.set(7);
    }
    storage.close();
    new (&lfs_backend()) Backend(0, file_size, lfs_storage());
    LfsStore r {};
    fj::open(r, storage, false);
    CHECK(r.theme.get() == 40);
    CHECK(r.expansion.get(0) == 112);
    CHECK(r.expansion.get(1) == 113);
    CHECK(r.expansion.get(2) == 110);
    CHECK(r.expansion.get(3) == 111);
    CHECK(r.heat_soak.get() == 7);
    storage.close();
    lfs_unmount(&ram_flash::fs);
    return out;
}

} // namespace

TEST_CASE("od3d::file_journal : IMP-501, un set() coûte un effacement de la flash au lieu de cinq") {
    const Erases before = count_erases<DirectLfs>();
    const Erases after = count_erases<BufferedLfs>();
    UNSCOPED_INFO("avant : " << before.per_set_x10 / 10.0 << " effacements par set(), " << before.transaction << " pour une transaction de 14");
    UNSCOPED_INFO("après : " << after.per_set_x10 / 10.0 << " effacements par set(), " << after.transaction << " pour une transaction de 14");
    CHECK(before.per_set_x10 >= 40); // mesuré par l'audit : 5
    CHECK(after.per_set_x10 <= 12); // un bloc recopié par set(), et de temps en temps les métadonnées de LittleFS
    CHECK(after.transaction <= 2);
    CHECK(before.transaction > 2 * after.transaction);
}

TEST_CASE("od3d::file_journal : IMP-501, beaucoup d'écritures sur LittleFS (changements de banque) sans rien perdre") {
    ram_flash::format();
    BufferedLfs storage { "od3d_reglages.bin" };
    lfs_storage_in_use = &storage;
    new (&lfs_backend()) Backend(0, file_size, lfs_storage());
    {
        LfsStore s {};
        fj::open(s, storage, false);
        for (uint16_t i = 0; i < 600; ++i) {
            s.expansion.set(i % 4, i);
            s.theme.set(uint8_t(i));
        }
    }
    storage.close();
    new (&lfs_backend()) Backend(0, file_size, lfs_storage());
    LfsStore r {};
    fj::open(r, storage, false);
    CHECK(r.theme.get() == uint8_t(599));
    CHECK(r.expansion.get(3) == 599);
    CHECK(r.expansion.get(0) == 596);
    storage.close();
    lfs_unmount(&ram_flash::fs);
}
