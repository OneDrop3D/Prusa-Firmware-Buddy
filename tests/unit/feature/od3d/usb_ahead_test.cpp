// Lecture du dossier de la clé par paquets (src/buddy/usb_ahead_od3d.cpp) sous le vrai FatFs du firmware (ff.c, ffconf.h),
// sur une clé FAT32 en mémoire. disk_read suit USBH_read (usbh_diskio.cpp) : read() d'abord, sinon la lecture demandée.
#include <catch2/catch_test_macros.hpp>

#include <buddy/fatfs.h>
#include <diskio.h>
#include <marlin_client.hpp>
#include <transfers/monitor.hpp>
#include <usb_ahead_od3d.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

using od3d::usb_ahead::Scope;

FATFS USBHFatFS;
transfers::Monitor transfers::Monitor::instance;

namespace {

constexpr DWORD sectors = 4 * 1024 * 1024; // 2 Go
std::unordered_map<DWORD, std::array<BYTE, 512>> disk;
bool plugged = true, printing = false;
thread_local int task = 1;
std::mutex volume; // le verrou de FatFs
DWORD now = 0; // horloge de FatFs
size_t heap = 40 * 1024;
unsigned requests = 0;
uint32_t clock_us = 0; // 1 ms par demande et 0,5 ms par secteur
DWORD furthest = 0;
std::function<void()> during_read; // une autre tâche, pendant la prochaine lecture de plusieurs secteurs

int raw_read(uint8_t *buff, uint32_t sector, uint32_t count) {
    ++requests;
    clock_us += 1000 + 500 * count;
    furthest = std::max(furthest, sector + count);
    if (!plugged || sector + count > sectors) {
        return RES_ERROR;
    }
    for (uint32_t i = 0; i < count; ++i) {
        const auto it = disk.find(sector + i);
        it == disk.end() ? (void)memset(buff + 512 * i, 0, 512) : (void)memcpy(buff + 512 * i, it->second.data(), 512);
    }
    if (count > 1 && during_read) {
        std::exchange(during_read, nullptr)();
    }
    return RES_OK;
}

struct Entry {
    std::string name;
    DWORD size;
    WORD date, time;
    bool operator==(const Entry &) const = default;
};

std::vector<Entry> list(const std::function<void(size_t)> &between = {}) {
    std::vector<Entry> out;
    DIR dir;
    REQUIRE(f_opendir(&dir, "/") == FR_OK);
    FILINFO info;
    while (f_readdir(&dir, &info) == FR_OK && info.fname[0]) {
        out.push_back({ info.fname, info.fsize, info.fdate, info.ftime });
        if (between) {
            between(out.size());
        }
    }
    f_closedir(&dir);
    return out;
}

std::string name(int i) {
    char s[80];
    snprintf(s, sizeof(s), "Support_moteur_V%03d_0.4n_0.2mm_PETG_COREONEMMU3_1h23m.bgcode", i);
    return s;
}

void write(const std::string &path, const std::string &text) {
    FIL f;
    REQUIRE(f_open(&f, path.c_str(), FA_CREATE_ALWAYS | FA_WRITE) == FR_OK);
    UINT done = 0;
    REQUIRE(f_write(&f, text.data(), text.size(), &done) == FR_OK);
    REQUIRE(f_close(&f) == FR_OK);
}

void format(int files, WORD cluster = 4096) {
    disk.clear();
    plugged = true;
    printing = false;
    task = 1;
    now = 0x5D960000;
    heap = 40 * 1024;
    transfers::Monitor::instance.current.reset();
    during_read = nullptr;
    std::vector<BYTE> work(64 * 1024);
    const MKFS_PARM options { FM_FAT32, 0, 0, 0, cluster };
    REQUIRE(f_mkfs("", &options, work.data(), work.size()) == FR_OK);
    REQUIRE(f_mount(&USBHFatFS, "", 1) == FR_OK);
    for (int i = 0; i < files; ++i) {
        write(name(i), std::string(i + 1, 'x'));
    }
}

unsigned count(const std::function<void()> &f) {
    USBHFatFS.winsect = DWORD(-1); // rien d'avance dans le secteur de FatFs
    requests = 0;
    f();
    return requests;
}

} // namespace

// ---- Ce que la carte donne à FatFs et au module ----

namespace marlin_client {
bool is_printing() { return printing; }
} // namespace marlin_client

uint32_t ticks_us() { return clock_us; }

extern "C" {
DSTATUS disk_initialize(BYTE) { return 0; }
DSTATUS disk_status(BYTE) { return plugged ? 0 : STA_NODISK; }
DRESULT disk_read(BYTE, BYTE *buff, LBA_t sector, UINT n) {
    if (const auto done = od3d::usb_ahead::read(buff, sector, n, raw_read)) {
        return DRESULT(*done);
    }
    return DRESULT(raw_read(buff, sector, n));
}
DRESULT disk_write(BYTE, const BYTE *buff, LBA_t sector, UINT n) {
    for (UINT i = 0; i < n; ++i) {
        memcpy(disk[sector + i].data(), buff + 512 * i, 512);
    }
    od3d::usb_ahead::forget();
    return RES_OK;
}
DRESULT disk_ioctl(BYTE, BYTE cmd, void *out) {
    if (cmd == GET_SECTOR_COUNT) {
        *static_cast<DWORD *>(out) = sectors;
    } else if (cmd == GET_BLOCK_SIZE) {
        *static_cast<DWORD *>(out) = 1;
    }
    return RES_OK;
}
DWORD get_fattime() {
    return ++now;
}
void *ff_memalloc(UINT n) { return malloc(n); }
void ff_memfree(void *p) { free(p); }
int ff_cre_syncobj(BYTE, FF_SYNC_t *) { return 1; }
int ff_req_grant(FF_SYNC_t) {
    volume.lock();
    return 1;
}
void ff_rel_grant(FF_SYNC_t) { volume.unlock(); }
int ff_del_syncobj(FF_SYNC_t) { return 1; }
TaskHandle_t xTaskGetCurrentTaskHandle() { return reinterpret_cast<TaskHandle_t>(uintptr_t(task)); }
size_t xPortGetFreeHeapSize() { return heap; }
void *malloc_fallible(size_t n) { return heap >= n ? malloc(n) : nullptr; }
}

TEST_CASE("Clé par paquets : le même dossier, trois fois moins de demandes", "[usb_ahead]") {
    for (const WORD cluster : { WORD(512), WORD(4096), WORD(32768) }) {
        for (const int files : { 0, 1, 5, 40, 200 }) {
            CAPTURE(cluster, files);
            format(files, cluster);
            std::vector<Entry> before, after;
            const unsigned one = count([&] { before = list(); });
            const unsigned packets = count([&] { Scope ahead; after = list(); });
            CHECK(before.size() == size_t(files));
            CHECK(before == after);
            CHECK(packets <= one);
            if (files >= 40 && cluster > 512) { // blocs de 4 Ko (petite clé) : la FAT est relue tous les deux paquets
                CHECK(packets * (cluster == 4096 ? 2 : 3) <= one);
            }
            // Ouvrir le dernier fichier, et en lire le contenu
            if (files) {
                char text[256] {};
                UINT n = 0;
                Scope ahead;
                FIL f;
                REQUIRE(f_open(&f, name(files - 1).c_str(), FA_READ) == FR_OK);
                REQUIRE(f_read(&f, text, sizeof(text), &n) == FR_OK);
                CHECK(std::string(text, n) == std::string(files, 'x'));
                f_close(&f);
            }
        }
    }
}

TEST_CASE("Clé par paquets : une écriture au milieu de la lecture se voit", "[usb_ahead]") {
    // La même suite d'actions avec et sans paquets : le même résultat, entrée par entrée
    const auto run = [](bool packets, int writer) {
        format(60);
        std::optional<Scope> ahead;
        if (packets) {
            ahead.emplace();
        }
        return list([&](size_t seen) {
            const int me = std::exchange(task, writer);
            if (seen % 7 == 0) {
                f_unlink(name(int(seen) + 1).c_str()); // juste devant le lecteur, dans le paquet déjà lu
            } else if (seen % 5 == 0) {
                write(name(int(seen) + 2), std::string(300 + seen, 'y'));
            }
            task = me;
        });
    };
    CHECK(run(false, 1) == run(true, 1)); // la même tâche
    CHECK(run(false, 2) == run(true, 2)); // une autre
}

TEST_CASE("Clé par paquets : écrite pendant que le paquet se lit", "[usb_ahead]") {
    format(40);
    list(); // le dossier commence au premier secteur de données
    const DWORD at = USBHFatFS.database;
    Scope ahead;
    BYTE *win = USBHFatFS.win;
    REQUIRE(disk_read(0, win, at, 1) == RES_OK);
    std::array<BYTE, 512> fresh;
    fresh.fill(0xA5);
    during_read = [&] { disk_write(0, fresh.data(), at + 2, 1); };
    REQUIRE(disk_read(0, win, at + 1, 1) == RES_OK); // lit le paquet, écrit pendant ce temps
    REQUIRE(!during_read);
    REQUIRE(disk_read(0, win, at + 2, 1) == RES_OK);
    CHECK(memcmp(win, fresh.data(), 512) == 0);
    USBHFatFS.winsect = DWORD(-1);
}

TEST_CASE("Clé par paquets : clé retirée, puis une autre", "[usb_ahead]") {
    format(40);
    Scope ahead;
    DIR dir;
    FILINFO info;
    REQUIRE(f_opendir(&dir, "/") == FR_OK);
    for (int i = 0; i < 6; ++i) {
        REQUIRE(f_readdir(&dir, &info) == FR_OK);
    }
    plugged = false;
    f_mount(nullptr, "", 1); // USBH_UserProcess, HOST_USER_DISCONNECTION
    od3d::usb_ahead::forget();
    CHECK(f_readdir(&dir, &info) != FR_OK);
    // Sans démontage encore : une erreur, pas un vieux dossier sans fin
    format(40);
    REQUIRE(f_opendir(&dir, "/") == FR_OK);
    plugged = false;
    int left = 0;
    while (f_readdir(&dir, &info) == FR_OK && info.fname[0]) {
        ++left;
    }
    CHECK(left < 40);
    // Une autre clé pendant que le même Scope vit
    format(3);
    CHECK(list().size() == 3);
}

TEST_CASE("Clé par paquets : seulement la tâche qui l'a demandé", "[usb_ahead]") {
    format(40);
    const unsigned alone = count([] { list(); });
    Scope ahead;
    task = 2;
    CHECK(count([] { list(); }) == alone);
    { // un second Scope, d'une autre tâche : sans effet, et il ne rend pas la place du premier
        Scope other;
        CHECK(count([] { list(); }) == alone);
    }
    task = 1;
    CHECK(count([] { list(); }) < alone);
    { // imbriqué
        Scope inner;
    }
    CHECK(count([] { list(); }) < alone);
}

TEST_CASE("Clé par paquets : ni impression, ni envoi, ni tas serré", "[usb_ahead]") {
    format(40);
    const unsigned alone = count([] { list(); });
    printing = true;
    CHECK(count([] { Scope ahead; list(); }) == alone);
    printing = false;
    transfers::Monitor::instance.current = 1;
    CHECK(count([] { Scope ahead; list(); }) == alone);
    transfers::Monitor::instance.current.reset();
    heap = 10 * 1024 - 1;
    CHECK(count([] { Scope ahead; list(); }) == alone);
    heap = 10 * 1024;
    CHECK(count([] { Scope ahead; list(); }) < alone);
}

TEST_CASE("Clé par paquets : dans un tampon prêté, sans rien prendre au tas", "[usb_ahead]") {
    format(200);
    for (int i = 0; i < 160; ++i) {
        f_unlink(name(i).c_str()); // leurs places restent à parcourir
    }
    const auto before = list();
    const unsigned alone = count([] { list(); }), four = count([] { Scope ahead; list(); });
    heap = 0;
    alignas(4) std::array<uint8_t, 4096 + 4> buffer;
    buffer.fill(0xEE);
    std::vector<Entry> after;
    CHECK(count([&] { Scope ahead(std::span(buffer).first(4096)); after = list(); }) < four);
    CHECK(after == before);
    CHECK(count([&] { Scope ahead(std::span(buffer).first(1024)); after = list(); }) < alone);
    CHECK(after == before);
    CHECK(count([&] { Scope ahead(std::span(buffer).first(1023)); after = list(); }) == alone);
    CHECK(count([&] { Scope ahead(std::span(buffer).first(3 * 1024)); after = list(); }) == four); // 6 secteurs : 4
    CHECK(after == before);
    CHECK(buffer[4096] == 0xEE);
}

TEST_CASE("Clé par paquets : jamais après la fin de la partition, jamais un tampon de fichier", "[usb_ahead]") {
    format(1);
    const DWORD end = USBHFatFS.database + (USBHFatFS.n_fatent - 2) * USBHFatFS.csize;
    Scope ahead;
    furthest = 0;
    for (DWORD s = end - 7; s < end; ++s) {
        REQUIRE(disk_read(0, USBHFatFS.win, s, 1) == RES_OK);
    }
    CHECK(furthest == end);
    USBHFatFS.winsect = DWORD(-1);
    // Le tampon d'un fichier qui se lit secteur par secteur : une demande chacun, comme sans Scope
    std::array<BYTE, 512> file_buffer;
    requests = 0;
    for (DWORD s = 0; s < 8; ++s) {
        disk_read(0, file_buffer.data(), USBHFatFS.database + s, 1);
    }
    CHECK(requests == 8);
}

TEST_CASE("Clé par paquets : deux tâches en même temps, une troisième écrit", "[usb_ahead]") {
    format(40);
    std::atomic<int> wrong { 0 };
    const auto reader = [&](int me) {
        task = me;
        for (int round = 0; round < 200; ++round) {
            Scope ahead;
            DIR dir;
            FILINFO info;
            int seen = 0;
            wrong += f_opendir(&dir, "/") != FR_OK;
            while (f_readdir(&dir, &info) == FR_OK && info.fname[0]) {
                seen += info.fname[0] == 'S'; // les fichiers que personne ne touche
            }
            f_closedir(&dir);
            wrong += seen != 40;
        }
    };
    std::thread a(reader, 2), b(reader, 3), c([&] {
        task = 4;
        for (int i = 0; i < 400; ++i) {
            FIL f;
            wrong += f_open(&f, "/autre.txt", FA_CREATE_ALWAYS | FA_WRITE) != FR_OK;
            f_close(&f);
            f_unlink("/autre.txt");
        }
    });
    a.join();
    b.join();
    c.join();
    CHECK(wrong == 0);
}

TEST_CASE("Clé où l'on a beaucoup effacé : readdir s'arrête et reprend", "[usb_ahead]") {
    format(700, 32768);
    for (int i = 0; i < 700; ++i) {
        if (i % 100 != 40 && i != 699) { // de longues suites effacées, un fichier de loin en loin
            f_unlink(name(i).c_str());
        }
    }
    const auto before = list();
    REQUIRE(before.size() == 8);
    for (const uint32_t us : { 0u, 1000u, 5000u, 20000u }) {
        CAPTURE(us);
        Scope ahead;
        DIR dir;
        FILINFO info;
        std::vector<Entry> after;
        REQUIRE(f_opendir(&dir, "/") == FR_OK);
        USBHFatFS.winsect = DWORD(-1);
        uint32_t longest = 0;
        int pauses = 0;
        for (;;) {
            const uint32_t start = clock_us;
            FRESULT res;
            {
                const od3d::usb_ahead::Slice slice(us + 1);
                res = f_readdir(&dir, &info);
            }
            longest = std::max(longest, clock_us - start);
            if (res == FR_LOCKED) {
                REQUIRE(++pauses < 1000);
                f_stat("/absent.gcode", nullptr); // une autre lecture entre deux
                continue;
            }
            REQUIRE(res == FR_OK);
            if (!info.fname[0]) {
                break;
            }
            after.push_back({ info.fname, info.fsize, info.fdate, info.ftime });
        }
        CHECK(after == before);
        CHECK(pauses > 0);
        CHECK(longest <= us + 1 + 3 * 3000); // au plus : un nom long à cheval sur deux paquets, la FAT
    }
    // Une autre tâche n'est jamais arrêtée
    const od3d::usb_ahead::Slice slice(0);
    task = 2;
    CHECK(list() == before);
    task = 1;
}
