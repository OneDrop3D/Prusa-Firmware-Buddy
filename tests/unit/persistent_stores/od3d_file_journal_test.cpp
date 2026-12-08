/// OneDrop3D (08/12) : nos réglages dans un fichier (feature/od3d/file_journal_od3d.hpp) — migration depuis l'EEPROM
/// par le mécanisme de Prusa, relecture après un redémarrage, fichier abîmé ou absent, réinitialisation
#include <catch2/catch_test_macros.hpp>
#include "dummy_eeprom_chip.h"
#include <journal/backend.hpp>
#include <journal/store.hpp>
#include <feature/od3d/file_journal_od3d.hpp>

#include <cstdio>
#include <new>
#include <vector>

using namespace journal;
namespace fj = od3d::file_journal;

namespace {

constexpr const char *test_path = "od3d_file_journal_test.bin";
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
