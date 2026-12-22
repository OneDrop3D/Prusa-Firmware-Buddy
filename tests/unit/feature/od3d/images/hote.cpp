/// @file
/// Voir hote.hpp. Remplace : l'USB sous USBH_read, le SPI sous W25xFlash, newlib (FILE, open, read…) au-dessus de
/// libsysbase. Le reste (FatFs, LittleFS, filesystem_fatfs.cpp, usbh_diskio.cpp, dirent.c, handle_manager.c) est celui du
/// dépôt.
#include "hote.hpp"

#include <algorithm>
#include <array>
#include <common/w25x.hpp>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <string>
#include <sys/iosupport.h>
#include <sys/mman.h>
#include <unistd.h>

#define DIR FATFS_DIR // comme screen_files_od3d.cpp
#include "ff_gen_drv.h"
#include "usbh_diskio.h"
#include "usbh_msc.h"
#undef DIR

#include <buddy/filesystem_fatfs.hpp>
#include <bsod/bsod.h>
#include <freertos/mutex.hpp>
#include <gui/od3d/perf_od3d.hpp>
#include <logging/log.hpp>
#include <timing.h>
#include <usbh_async_diskio.hpp>

void filesystem_littlefs_init();

namespace od3d::perf {
Usb usb;
void note(Step, uint32_t, uint32_t, const Usb &) {}
#ifdef BANC_NOTE_PREP
void note_prep(Prep) {}
#endif
} // namespace od3d::perf

namespace banc {

Modele modele;
Comptes comptes;
double horloge_us = 1e6;
size_t tas_total = 0, tas_pris = 0, tas_pris_max = 0;
bool en_fond_maintenant = false;
double fond_cle_us = 0;
int verrous_pris = 0;
bool cle_interdite = false;

namespace {
    constexpr uint32_t secteurs_total = 16u << 20; // 8 Go, jamais touchés en entier (mmap)
    uint8_t *disque = nullptr;
    uint8_t *flash = nullptr;
} // namespace

} // namespace banc

using namespace banc;

uint32_t ticks_us() { return uint32_t(horloge_us); }
uint32_t ticks_ms() { return uint32_t(horloge_us / 1000); }
uint32_t ticks_s() { return uint32_t(horloge_us / 1e6); }

bool banc_in_stack(const void *address) {
    const auto top = reinterpret_cast<uintptr_t>(pthread_get_stackaddr_np(pthread_self()));
    const auto at = reinterpret_cast<uintptr_t>(address);
    return at < top && at >= top - pthread_get_stacksize_np(pthread_self());
}

// ---- La clé ----

USBH_HandleTypeDef hUsbHostHS;

USBH_StatusTypeDef USBH_MSC_Read(USBH_HandleTypeDef *, uint8_t, uint32_t sector, uint8_t *data, uint32_t count) {
    if (sector + count > secteurs_total) {
        return USBH_FAIL;
    }
    if (!en_fond_maintenant && cle_interdite) {
        printf("L'INTERFACE LIT LA CLE (secteur %u)\n", sector);
        abort(); // la pile dit qui : lldb, bt
    }
    if (!en_fond_maintenant && fond_cle_us > horloge_us) {
        horloge_us = fond_cle_us; // le verrou de FatFs : la tâche de fond finit d'abord
    }
    ++comptes.demandes;
    comptes.secteurs += count;
    comptes.seules += count == 1;
    passe(modele.usb_demande_us + modele.usb_secteur_us * count);
    memcpy(data, disque + size_t(sector) * 512, count * 512);
    return USBH_OK;
}

USBH_StatusTypeDef USBH_MSC_Write(USBH_HandleTypeDef *, uint8_t, uint32_t sector, uint8_t *data, uint32_t count) {
    if (sector + count > secteurs_total) {
        return USBH_FAIL;
    }
    comptes.ecrits += count;
    memcpy(disque + size_t(sector) * 512, data, count * 512);
    return USBH_OK;
}

USBH_StatusTypeDef USBH_MSC_GetLUNInfo(USBH_HandleTypeDef *, uint8_t, MSC_LUNTypeDef *info) {
    *info = {};
    info->capacity.block_nbr = secteurs_total;
    info->capacity.block_size = 512;
    return USBH_OK;
}

int USBH_MSC_UnitIsReady(USBH_HandleTypeDef *, uint8_t) { return 1; }

/// La tâche USBH_MSC_WorkerTask sert la demande : ici, tout de suite
BaseType_t xQueueSend(QueueHandle_t, const void *item, uint32_t) {
    UsbhMscRequest *r = *static_cast<UsbhMscRequest *const *>(item);
    r->result = r->operation == UsbhMscRequest::UsbhMscRequestOperation::Read
        ? USBH_MSC_Read(&hUsbHostHS, r->lun, r->sector_nbr, r->data, r->count)
        : USBH_MSC_Write(&hUsbHostHS, r->lun, r->sector_nbr, r->data, r->count);
    if (r->callback) {
        r->callback(r->result, r->callback_param1, r->callback_param2);
    }
    return pdPASS;
}

BaseType_t xQueueReceive(QueueHandle_t, void *, uint32_t) { abort(); }

extern "C" {
FATFS USBHFatFS;
char USBHPath[4];

/// Une date de plus à chaque fichier : les derniers écrits sont les plus récents
DWORD get_fattime(void) {
    static uint32_t n = 0;
    ++n; // 2 s chacun, à partir du 1/12/2026
    return (46u << 25) | (12u << 21) | ((1 + n / 43200) << 16) | ((n / 1800 % 24) << 11) | ((n / 30 % 60) << 5) | (n % 30);
}
}

void banc::remonte_cle() {
    f_mount(nullptr, USBHPath, 0);
    f_mount(&USBHFatFS, USBHPath, 0);
}

void banc::cle_neuve() {
    static const bool liee = [] {
        FATFS_LinkDriver(&USBH_Driver, USBHPath);
        filesystem_fatfs_init();
        return true;
    }();
    (void)liee;
    if (disque) {
        f_mount(nullptr, USBHPath, 0);
        munmap(disque, size_t(secteurs_total) * 512);
    }
    disque = static_cast<uint8_t *>(mmap(nullptr, size_t(secteurs_total) * 512, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0));
    static uint32_t work[16384];
    const MKFS_PARM format { .fmt = FM_FAT32, .n_fat = 2, .align = 0, .n_root = 0, .au_size = 32768 };
    if (disque == MAP_FAILED || f_mkfs(USBHPath, &format, work, sizeof(work)) != FR_OK) {
        printf("clé : formatage impossible\n");
        exit(1);
    }
    f_mount(&USBHFatFS, USBHPath, 0);
}

// ---- La mémoire externe ----

W25xFlash &W25xFlash::instance() {
    static W25xFlash f;
    return f;
}

void W25xFlash::read(uint32_t addr, uint8_t *data, uint32_t len) {
    ++comptes.flash_lectures;
    comptes.flash_octets += len;
    passe(modele.flash_demande_us + modele.flash_octet_us * len);
    memcpy(data, flash + addr, len);
}

void W25xFlash::program(uint32_t addr, const uint8_t *data, uint32_t len) {
    comptes.flash_ecrits += len;
    passe((modele.flash_demande_us + modele.flash_page_us) * ((addr % 256 + len + 255) / 256) + modele.flash_octet_us * len);
    for (uint32_t i = 0; i < len; ++i) {
        flash[addr + i] &= data[i]; // NOR : seulement de 1 à 0
    }
}

void W25xFlash::erase_block(uint32_t addr) {
    ++comptes.effaces;
    passe(modele.flash_efface_us);
    memset(flash + addr, 0xff, block_size);
}

void banc::flash_neuve() {
    // Une seule par processus : filesystem_littlefs_mount ne monte qu'une fois
    if (!flash) {
        flash = static_cast<uint8_t *>(malloc(8 << 20));
        memset(flash, 0xff, 8 << 20);
        filesystem_littlefs_init();
        // Les ressources de l'imprimante (images, textes, pages web) : LittleFS les parcourt pour trouver une place libre
        mkdir("/system/res", 0777);
        const std::string plein(1 << 20, 'r');
        for (int i = 0; i < 24; ++i) {
            const size_t taille = i < 2 ? plein.size() : 48 * 1024;
            const int fd = open(("/system/res/" + std::to_string(i)).c_str(), O_WRONLY | O_CREAT, 0666);
            if (fd < 0 || ::write(fd, plein.data(), taille) != ssize_t(taille) || ::close(fd) != 0) {
                printf("mémoire externe : remplissage impossible\n");
                exit(1);
            }
        }
    }
}

// ---- Le reste de la carte ----

bool filesystem_path_has_short_names(const char *path) { return filesystem_fatfs_is_device(FindDevice(path)); }
void internal::log(const char *, ...) {}
bool file_exists(const char *) { abort(); } // identités des fichiers chiffrés : jamais ouvertes ici
bool make_dirs(std::string_view) { abort(); }
extern "C" int mbedtls_hardware_poll(void *, unsigned char *, size_t, size_t *) { return -1; } // aucun chiffrement ici

[[noreturn]] void _bsod(const char *fmt, const char *file, int line, ...) {
    printf("ECRAN BLEU %s (%s:%d)\n", fmt, file, line);
    exit(1);
}

/// Le verrou de FatFs (ffsystem.c), pas récursif
int banc_verrou(int prendre) {
    static freertos::Mutex m;
    prendre ? m.lock() : m.unlock();
    return pdTRUE;
}

void freertos::Mutex::lock() {
    if (pris) {
        printf("BLOQUE : un verrou (FatFs, LittleFS) est repris sans avoir été rendu\n");
        exit(1);
    }
    pris = true;
    ++banc::verrous_pris;
}
extern "C" uint32_t rand_u() { return 4; }

// ---- Le tas ----
// malloc et free du code du dépôt (new reste celui du Mac : le banc lui-même)

namespace {
struct Blocs {
    std::array<std::pair<void *, size_t>, 4096> places {};
    std::pair<void *, size_t> *trouve(void *p) {
        for (size_t i = (reinterpret_cast<uintptr_t>(p) >> 4) % places.size(), n = 0; n < places.size(); ++n, i = (i + 1) % places.size()) {
            if (places[i].first == p) {
                return &places[i];
            }
        }
        return nullptr;
    }
} blocs;

void *prend(size_t size, bool faillible) {
    const size_t bytes = ((size + 7) & ~size_t(7)) + 8;
    if (tas_total && tas_pris + bytes > tas_total) {
        if (!faillible) {
            printf("ECRAN BLEU Out of heap memory (%zu o)\n", size);
            exit(1);
        }
        return nullptr;
    }
    void *p = calloc(1, size ? size : 1); // celui du Mac (calloc n'est pas remplacé)
    memset(p, 0xa5, size);
    if (auto *place = blocs.trouve(nullptr)) {
        *place = { p, bytes };
        tas_pris += bytes;
        tas_pris_max = std::max(tas_pris_max, tas_pris);
    }
    return p;
}
} // namespace

extern "C" {
void *malloc(size_t size) { return prend(size, false); }
void *malloc_fallible(size_t size) { return prend(size, true); }
void *calloc_fallible(size_t n, size_t size) {
    void *p = prend(n * size, true);
    return p ? memset(p, 0, n * size) : nullptr;
}
void free(void *p) {
    if (auto *place = p ? blocs.trouve(p) : nullptr) {
        tas_pris -= place->second;
        *place = { reinterpret_cast<void *>(1), 0 }; // tombe : la chaîne de recherche continue
        static const auto real_free = reinterpret_cast<void (*)(void *)>(dlsym(RTLD_NEXT, "free"));
        real_free(p);
        return;
    }
    static const auto real_free = reinterpret_cast<void (*)(void *)>(dlsym(RTLD_NEXT, "free"));
    real_free(p);
}
size_t xPortGetFreeHeapSize(void) { return tas_total ? tas_total - tas_pris : 1 << 20; }
}

// ---- newlib : open, read… sur libsysbase, puis FILE ----
// Définis dans l'exécutable : le vrai code les trouve à la place de ceux du Mac, sans rien changer à ses sources. Un
// chemin hors de /usb et /system, un descripteur ou un FILE du Mac vont à la bibliothèque du Mac.

struct _reent banc_reent;

namespace {

constexpr int fd_base = 1000; // au-dessus des descripteurs du Mac

int device_of(const char *path) {
    return strncmp(path, "/usb", 4) == 0 || strncmp(path, "/system", 7) == 0 ? FindDevice(path) : -1;
}

template <class F>
F real(F, const char *name) {
    return reinterpret_cast<F>(dlsym(RTLD_NEXT, name));
}

template <class T>
T done(T result) {
    if (result < 0) {
        *__error() = banc_reent._errno; // pour les sources qui n'incluent pas reent.h
    }
    return result;
}

#define ON_HANDLE(fd, call, name, ...)                 \
    if (fd < fd_base) {                                \
        return real(name, #name)(__VA_ARGS__);         \
    }                                                  \
    __handle *h = __get_handle(fd - fd_base);          \
    if (!h) {                                          \
        errno = EBADF;                                 \
        return -1;                                     \
    }                                                  \
    const devoptab_t &dev = *devoptab_list[h->device]; \
    return done(call)

} // namespace

extern "C" {

int open(const char *path, int flags, ...) {
    va_list args;
    va_start(args, flags);
    const int mode = flags & O_CREAT ? va_arg(args, int) : 0;
    va_end(args);
    const int dev = device_of(path);
    if (dev < 0) {
        return real(open, "open")(path, flags, mode);
    }
    const int fd = __alloc_handle(dev);
    if (fd < 0) {
        return -1;
    }
    if (devoptab_list[dev]->open_r(&banc_reent, __get_handle(fd)->fileStruct, path, flags, mode) == -1) {
        __release_handle(fd);
        return done(-1);
    }
    return fd + fd_base;
}

int close(int fd) {
    if (fd < fd_base) {
        return real(close, "close")(fd);
    }
    __handle *h = __get_handle(fd - fd_base);
    if (!h) {
        return -1;
    }
    const int result = devoptab_list[h->device]->close_r(&banc_reent, h->fileStruct);
    __release_handle(fd - fd_base);
    return done(result);
}

ssize_t read(int fd, void *data, size_t len) { ON_HANDLE(fd, dev.read_r(&banc_reent, h->fileStruct, static_cast<char *>(data), len), read, fd, data, len); }
ssize_t write(int fd, const void *data, size_t len) { ON_HANDLE(fd, dev.write_r(&banc_reent, h->fileStruct, static_cast<const char *>(data), len), write, fd, data, len); }
off_t lseek(int fd, off_t pos, int dir) { ON_HANDLE(fd, dev.seek_r(&banc_reent, h->fileStruct, pos, dir), lseek, fd, pos, dir); }
int fstat(int fd, struct stat *st) { ON_HANDLE(fd, dev.fstat_r(&banc_reent, h->fileStruct, st), fstat, fd, st); }
int fsync(int fd) { ON_HANDLE(fd, dev.fsync_r(&banc_reent, h->fileStruct), fsync, fd); }

int stat(const char *path, struct stat *st) {
    const int dev = device_of(path);
    return dev < 0 ? real(stat, "stat")(path, st) : done(devoptab_list[dev]->stat_r(&banc_reent, path, st));
}
int unlink(const char *path) {
    const int dev = device_of(path);
    return dev < 0 ? real(unlink, "unlink")(path) : done(devoptab_list[dev]->unlink_r(&banc_reent, path));
}
int mkdir(const char *path, mode_t mode) {
    const int dev = device_of(path);
    return dev < 0 ? real(mkdir, "mkdir")(path, mode) : done(devoptab_list[dev]->mkdir_r(&banc_reent, path, mode));
}
int rename(const char *from, const char *to) {
    const int dev = device_of(from);
    return dev < 0 ? real(rename, "rename")(from, to) : done(devoptab_list[dev]->rename_r(&banc_reent, from, to));
}

} // extern "C"

namespace {

/// Le FILE de newlib nano, tel que l'ELF de la carte le montre : fseek vide toujours le tampon (_fseeko_r n'appelle pas
/// fstat : pas d'optimisation), fread passe toujours par le tampon (jamais de lecture directe dans celui de l'appelant).
/// Lecture et écriture simples seulement : ce que ce code demande.
struct NFile {
    int fd = -1;
    char *buf = nullptr, *own = nullptr;
    size_t size = 0, pos = 0, len = 0;
    bool writing = false, eof = false, err = false;
    char one;

    bool refill() {
        if (!buf) {
            buf = own = static_cast<char *>(malloc(size = 1024)); // BUFSIZ : st_blksize vaut 0
        }
        const ssize_t n = ::read(fd, buf, size);
        pos = 0;
        len = n > 0 ? size_t(n) : 0;
        eof = eof || n == 0;
        err = err || n < 0;
        return len > 0;
    }
};

std::array<NFile, 8> files;

NFile *ours(FILE *f) {
    NFile *n = reinterpret_cast<NFile *>(f);
    return n >= files.data() && n < files.data() + files.size() ? n : nullptr;
}

} // namespace

extern "C" {

FILE *fopen(const char *path, const char *mode) {
    if (device_of(path) < 0) {
        return real(fopen, "fopen")(path, mode);
    }
    const bool write = mode[0] != 'r';
    const int fd = open(path, write ? O_WRONLY | O_CREAT | (mode[0] == 'a' ? O_APPEND : O_TRUNC) : O_RDONLY, 0666);
    if (fd < 0) {
        return nullptr;
    }
    for (NFile &n : files) {
        if (n.fd < 0) {
            n = { .fd = fd, .writing = write };
            return reinterpret_cast<FILE *>(&n);
        }
    }
    close(fd);
    return nullptr;
}

int fclose(FILE *f) {
    NFile *n = ours(f);
    if (!n) {
        return real(fclose, "fclose")(f);
    }
    const int result = close(n->fd);
    free(n->own);
    *n = {};
    return result;
}

int setvbuf(FILE *f, char *buf, int mode, size_t size) {
    NFile *n = ours(f);
    if (!n) {
        return real(setvbuf, "setvbuf")(f, buf, mode, size);
    }
    free(std::exchange(n->own, nullptr));
    n->pos = n->len = 0;
    n->buf = mode == _IONBF ? &n->one : buf;
    n->size = mode == _IONBF ? 1 : size;
    return 0;
}

size_t fread(void *out, size_t size, size_t count, FILE *f) {
    NFile *n = ours(f);
    if (!n) {
        return real(fread, "fread")(out, size, count, f);
    }
    const size_t want = size * count;
    size_t got = 0;
    while (got < want) {
        if (n->pos == n->len && !n->refill()) {
            break;
        }
        const size_t k = std::min(want - got, n->len - n->pos);
        passe(modele.octet_qoi_us * k);
        memcpy(static_cast<char *>(out) + got, n->buf + n->pos, k);
        n->pos += k;
        got += k;
    }
    return size ? got / size : 0;
}

int fgetc(FILE *f) {
    NFile *n = ours(f);
    if (!n) {
        return real(fgetc, "fgetc")(f);
    }
    passe(modele.octet_fgetc_us);
    return n->pos == n->len && !n->refill() ? EOF : uint8_t(n->buf[n->pos++]);
}

size_t fwrite(const void *data, size_t size, size_t count, FILE *f) {
    NFile *n = ours(f);
    if (!n) {
        return real(fwrite, "fwrite")(data, size, count, f);
    }
    return size && ::write(n->fd, data, size * count) == ssize_t(size * count) ? count : 0; // sans tampon : rien ici ne mesure une écriture par FILE
}

long ftell(FILE *f) {
    NFile *n = ours(f);
    return n ? long(lseek(n->fd, 0, SEEK_CUR)) - long(n->len - n->pos) : real(ftell, "ftell")(f);
}

int fseek(FILE *f, long offset, int whence) {
    NFile *n = ours(f);
    if (!n) {
        return real(fseek, "fseek")(f, offset, whence);
    }
    if (whence == SEEK_CUR) {
        offset += ftell(f);
        whence = SEEK_SET;
    }
    if (lseek(n->fd, offset, whence) < 0) {
        return -1;
    }
    n->pos = n->len = 0;
    n->eof = false;
    return 0;
}

int fseeko(FILE *f, off_t offset, int whence) { return ours(f) ? fseek(f, long(offset), whence) : real(fseeko, "fseeko")(f, offset, whence); }
off_t ftello(FILE *f) { return ours(f) ? ftell(f) : real(ftello, "ftello")(f); }
void rewind(FILE *f) { ours(f) ? (void)fseek(f, 0, SEEK_SET), (void)(ours(f)->err = false) : real(rewind, "rewind")(f); }
int feof(FILE *f) { return ours(f) ? ours(f)->eof : real(feof, "feof")(f); }
int ferror(FILE *f) { return ours(f) ? ours(f)->err : real(ferror, "ferror")(f); }
int fileno(FILE *f) { return ours(f) ? ours(f)->fd : real(fileno, "fileno")(f); }

} // extern "C"
