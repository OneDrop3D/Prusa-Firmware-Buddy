/// Images gardées (thumb_store) sur la vraie LittleFS, W25X simulée : ce qui est gardé se relit, le plus ancien part, une
/// coupure de courant ou une flash pleine ne laisse jamais une image fausse
#include "littlefs_sim.hpp"

#include <catch2/catch_test_macros.hpp>

#include <Rect16.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <optional>
#include <span>
#include <vector>
#include <set>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace {

std::unique_ptr<LfsSim> sim;
std::array<lfs_file_t, 4> files;
std::array<bool, 4> used {};

long worst_call = 0; ///< lectures du pire appel : le verrou de la LittleFS est tenu d'un bout à l'autre
int result(int r) {
    static long before = 0;
    worst_call = std::max(worst_call, sim->reads - before);
    before = sim->reads;
    errno = r == LFS_ERR_NOSPC ? ENOSPC : r < 0 ? EIO
                                                : errno;
    return r < 0 ? -1 : r;
}
const char *in_lfs(const char *path) { return path + strlen("/system"); }

int sim_open(const char *path, int flags, int = 0) {
    const int fd = int(std::ranges::find(used, false) - used.begin());
    REQUIRE(fd < int(used.size())); // un fichier oublié ouvert
    const int f = flags == O_RDONLY ? int(LFS_O_RDONLY) : LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC;
    if (result(lfs_file_open(&sim->lfs, &files[fd], in_lfs(path), f)) < 0) {
        return -1;
    }
    used[fd] = true;
    return fd;
}
int sim_close(int fd) {
    used[fd] = false;
    return result(lfs_file_close(&sim->lfs, &files[fd]));
}
ssize_t sim_read(int fd, void *to, size_t n) { return result(lfs_file_read(&sim->lfs, &files[fd], to, n)); }
ssize_t sim_write(int fd, const void *from, size_t n) { return result(lfs_file_write(&sim->lfs, &files[fd], from, n)); }
off_t sim_lseek(int fd, off_t to, int) { return result(lfs_file_seek(&sim->lfs, &files[fd], to, LFS_SEEK_SET)); }
int sim_fstat(int fd, struct stat *st) {
    st->st_size = lfs_file_size(&sim->lfs, &files[fd]);
    return 0;
}
int sim_stat(const char *path, struct stat *st) {
    lfs_info info;
    const int r = result(lfs_stat(&sim->lfs, in_lfs(path), &info));
    st->st_size = info.size;
    return r;
}
int sim_unlink(const char *path) { return result(lfs_remove(&sim->lfs, in_lfs(path))); }
int sim_mkdir(const char *path, int) { return result(lfs_mkdir(&sim->lfs, in_lfs(path))); }

struct SimDir {
    lfs_dir_t dir;
    dirent entry;
};
SimDir *sim_opendir(const char *path) {
    SimDir *d = new SimDir;
    if (result(lfs_dir_open(&sim->lfs, &d->dir, in_lfs(path))) == 0) {
        return d;
    }
    delete d;
    return nullptr;
}
dirent *sim_readdir(SimDir *d) {
    lfs_info info;
    if (lfs_dir_read(&sim->lfs, &d->dir, &info) <= 0) {
        return nullptr;
    }
    strcpy(d->entry.d_name, info.name);
    d->entry.d_type = info.type == LFS_TYPE_DIR ? DT_DIR : DT_REG;
    return &d->entry;
}
void sim_closedir(SimDir *d) {
    lfs_dir_close(&sim->lfs, &d->dir);
    delete d;
}

} // namespace

// thumb_store_od3d.cpp sur la simulation : ses en-têtes et ses appels portent les mêmes noms
#define open      sim_open
#define close     sim_close
#define read      sim_read
#define write     sim_write
#define lseek     sim_lseek
#define fstat     sim_fstat
#define stat(...) sim_stat(__VA_ARGS__)
#define unlink    sim_unlink
#define mkdir     sim_mkdir
#define opendir   sim_opendir
#define readdir   sim_readdir
#define closedir  sim_closedir
#define DIR       SimDir
#include <gui/od3d/thumb_store_od3d.cpp>
#include <gui/od3d/thumb_work_od3d.hpp>

using namespace od3d;
using namespace od3d::thumb_store;

std::vector<uint8_t> drawn;
bool od3d::draw_thumb(AbstractByteReader &kept, Rect16, uint16_t, uint16_t, uint16_t, const ThumbTint &) {
    drawn.clear();
    std::array<std::byte, 64> chunk;
    for (auto got = kept.read(chunk); !got.empty(); got = kept.read(chunk)) {
        for (std::byte b : got) {
            drawn.push_back(uint8_t(b));
        }
    }
    return true;
}

namespace {

std::vector<uint8_t> image(uint32_t seed, size_t size) {
    std::vector<uint8_t> bytes(size);
    for (size_t i = 0; i < size; ++i) {
        bytes[i] = uint8_t((seed * 2654435761u + i * 97) >> 8);
    }
    return bytes;
}
bool put(Writer &w, const std::vector<uint8_t> &bytes) {
    for (size_t i = 0; i < bytes.size(); i += 7) { // par petits morceaux, comme un QOI
        if (!w.write(std::as_bytes(std::span(bytes)).subspan(i, std::min<size_t>(7, bytes.size() - i)))) {
            return false;
        }
    }
    return true;
}
Writer::Open keep_small(uint32_t key, uint32_t time, size_t size = 2700, std::span<const uint32_t> keep = {}, bool *kept = nullptr) {
    Writer w;
    print_info::FileInfo info;
    info.seconds = key;
    const auto open = w.open(key, time, &info, keep);
    if (open == Writer::Open::ok) {
        const bool ok = put(w, image(key, size)) && w.commit();
        if (kept) {
            *kept = ok;
        }
    }
    return open;
}
bool shows(uint32_t key, uint32_t time, ThumbSize size, const std::vector<uint8_t> &expected) {
    return thumb_store::draw(key, time, size, Rect16()) && drawn == expected;
}
void fresh() {
    sim = std::make_unique<LfsSim>();
    used = {};
    lfs_mkdir(&sim->lfs, "/od3d_vign");
    lfs_mkdir(&sim->lfs, "/od3d_vign/p");
    lfs_mkdir(&sim->lfs, "/od3d_vign/g");
    forget_all(); // compte remis à zéro
}

/// La mémoire externe d'une imprimante sous la .58 : les fichiers du firmware (3,7 Mo), et 64 images dans un seul dossier, dont
/// le journal porte les écritures d'avant
void like_58(int written) {
    sim = std::make_unique<LfsSim>(4096);
    used = {};
    const auto file = [](const char *path, size_t size) {
        const std::vector<uint8_t> bytes(size, 0x5a);
        lfs_file_t f;
        REQUIRE(lfs_file_open(&sim->lfs, &f, path, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC) == 0);
        REQUIRE(lfs_file_write(&sim->lfs, &f, bytes.data(), size) == lfs_ssize_t(size));
        REQUIRE(lfs_file_close(&sim->lfs, &f) == 0);
    };
    lfs_mkdir(&sim->lfs, "/res");
    for (int i = 0; i < 47; ++i) {
        file(("/res/" + std::to_string(i)).c_str(), 78'000);
    }
    lfs_mkdir(&sim->lfs, "/od3d_vign");
    std::set<std::string> kept;
    uint32_t key = 777;
    for (int i = 0; i < written; ++i) {
        if (kept.size() == 64) {
            lfs_remove(&sim->lfs, ("/od3d_vign/" + *kept.begin()).c_str());
            kept.erase(kept.begin());
        }
        std::array<char, 12> name;
        snprintf(name.data(), name.size(), "%08x", unsigned(key = key * 1103515245u + 12345u));
        file((std::string("/od3d_vign/") + name.data()).c_str(), 2500 + key % 3000);
        kept.insert(name.data());
    }
}
void set_metadata_max(uint32_t bytes) { sim->config.metadata_max = bytes; }

} // namespace

TEST_CASE("thumb_store : mise à jour depuis la .58, le chien de garde n'attend jamais la mémoire externe") {
    // Une lecture : 15 à 30 µs, le verrou de la LittleFS tenu pendant tout un appel ; le chien de garde coupe à 4 s. La .59
    // effaçait en fond, à 1024 : 280 000 à 594 000 lectures d'un coup
    for (const int written : { 30, 64, 150, 300, 400 }) {
        CAPTURE(written);
        like_58(written);
        REQUIRE(sim->remount(1024) == 0); // la nouvelle version
        sim->reads = 0;
        startup(set_metadata_max);
        CHECK(sim->reads < 250'000); // une fois, avant le chien de garde
        CHECK(sim->config.metadata_max == 1024);
        lfs_dir_t d;
        lfs_info info;
        int files = 0;
        REQUIRE(lfs_dir_open(&sim->lfs, &d, "/od3d_vign") == 0);
        while (lfs_dir_read(&sim->lfs, &d, &info) > 0) {
            files += info.type == LFS_TYPE_REG;
        }
        lfs_dir_close(&sim->lfs, &d);
        CHECK(files == 0);
        sim->reads = 0;
        startup(set_metadata_max); // les démarrages suivants
        CHECK(sim->reads < 2'000);

        kept_count = { -1, -1 };
        worst_call = 0;
        for (uint32_t i = 0; i < 250; ++i) { // jusqu'à une mémoire pleine
            keep_small(1000 + i * 7919, 5000 + i, 7000);
            Writer w;
            if (w.open(1000 + i * 7919, 5000 + i, nullptr, {}) == Writer::Open::ok && put(w, image(i, 18'000))) {
                w.next_image();
                if (put(w, image(i + 1, 18'000))) {
                    w.commit();
                }
            }
        }
        CHECK(worst_call < 30'000);
        CHECK(state(1000 + 249 * 7919, 5249, ThumbSize::grid) == State::ready);
    }
}

TEST_CASE("thumb_store : ce qui est gardé se relit, à chaque taille") {
    fresh();
    REQUIRE(keep_small(7, 1000) == Writer::Open::ok);
    print_info::FileInfo info;
    CHECK(state(7, 1000, ThumbSize::grid, &info) == State::ready);
    CHECK(info.seconds == 7);
    CHECK(shows(7, 1000, ThumbSize::grid, image(7, 2700)));
    CHECK(state(7, 1001, ThumbSize::grid) == State::absent); // remplacé sur la clé
    CHECK(state(7, 1000, ThumbSize::home) == State::absent); // le grand pas encore

    {
        Writer w;
        REQUIRE(w.open(7, 1000, nullptr, {}) == Writer::Open::ok);
        REQUIRE(put(w, image(8, 4321)));
        w.next_image();
        REQUIRE(put(w, image(9, 6000)));
        CHECK(state(7, 1000, ThumbSize::printing) == State::absent); // pas fini
        REQUIRE(w.commit());
    }
    CHECK(shows(7, 1000, ThumbSize::printing, image(8, 4321)));
    CHECK(shows(7, 1000, ThumbSize::home, image(9, 6000)));

    CHECK(keep_small(20, 1000, 0) == Writer::Open::ok); // sans vignette
    CHECK(state(20, 1000, ThumbSize::grid) == State::no_image);
    CHECK(state(20, 1000, ThumbSize::home) == State::no_image);
    CHECK_FALSE(thumb_store::draw(20, 1000, ThumbSize::grid, Rect16()));
    CHECK_FALSE(writing());
}

TEST_CASE("thumb_store : plein, le plus ancien part, jamais ce que l'écran attend") {
    fresh();
    for (uint32_t i = 0; i < max_kept(false) + 30; ++i) {
        REQUIRE(keep_small(1000 + i * 7919, 5000 + i, 300) == Writer::Open::ok);
    }
    for (uint32_t i = 0; i < max_kept(false) + 30; ++i) {
        CHECK(state(1000 + i * 7919, 5000 + i, ThumbSize::grid) == (i < 30 ? State::absent : State::ready));
    }
    CHECK(keep_small(1, 4000, 300) == Writer::Open::older); // plus ancien que tous : personne ne part
    CHECK(state(1000 + 30 * 7919, 5030, ThumbSize::grid) == State::ready);

    // Une page de 4 fichiers très anciens : tous gardés, aucun ne chasse l'autre
    const std::array<uint32_t, 4> page { 1, 2, 3, 4 };
    for (const uint32_t k : page) {
        REQUIRE(keep_small(k, 4000 + k, 300, page) == Writer::Open::ok);
    }
    for (const uint32_t k : page) {
        CHECK(state(k, 4000 + k, ThumbSize::grid) == State::ready);
    }
}

TEST_CASE("thumb_store : coupure de courant à tout moment, jamais une image fausse") {
    int kept = 0;
    for (long after = 0; after < 9000; after += 211) {
        fresh();
        REQUIRE(keep_small(5, 50) == Writer::Open::ok);
        sim->programs_left = after;
        keep_small(6, 60);
        sim->programs_left = -1;
        used = {};
        REQUIRE(sim->remount(1024) == 0);
        CHECK(shows(5, 50, ThumbSize::grid, image(5, 2700))); // l'ancienne est intacte
        if (state(6, 60, ThumbSize::grid) != State::absent) {
            CHECK(shows(6, 60, ThumbSize::grid, image(6, 2700)));
            ++kept;
        }
        REQUIRE(keep_small(6, 60) == Writer::Open::ok); // refaite ensuite
        CHECK(shows(6, 60, ThumbSize::grid, image(6, 2700)));
    }
    CHECK(kept > 0);
}

TEST_CASE("thumb_store : lecture abandonnée, le reste est ignoré puis écrasé") {
    fresh();
    {
        Writer w;
        const print_info::FileInfo info;
        REQUIRE(w.open(5, 50, &info, {}) == Writer::Open::ok);
        REQUIRE(put(w, image(5, 1500)));
    }
    CHECK(state(5, 50, ThumbSize::grid) == State::absent);
    REQUIRE(keep_small(5, 50) == Writer::Open::ok);
    CHECK(shows(5, 50, ThumbSize::grid, image(5, 2700)));
}

TEST_CASE("thumb_store : flash pleine, 4 anciens partent et la suite marche ; en panne, rien de faux") {
    fresh();
    lfs_file_t f;
    REQUIRE(lfs_file_open(&sim->lfs, &f, "/gros", LFS_O_WRONLY | LFS_O_CREAT) == 0);
    const std::vector<uint8_t> chunk(4096 * 16);
    for (int i = 0; i < 108; ++i) { // ~1730 blocs
        REQUIRE(lfs_file_write(&sim->lfs, &f, chunk.data(), chunk.size()) == lfs_ssize_t(chunk.size()));
    }
    REQUIRE(lfs_file_close(&sim->lfs, &f) == 0);
    int refused = 0;
    for (uint32_t i = 0; i < 90; ++i) {
        bool kept = false;
        for (int attempt = 0; attempt < 3 && !kept; ++attempt) {
            keep_small(100 + i, 100 + i, 15000, {}, &kept);
            refused += !kept;
        }
        CHECK(kept);
        CHECK(shows(100 + i, 100 + i, ThumbSize::grid, image(100 + i, 15000)));
    }
    CHECK(refused > 0); // la flash s'est bien remplie

    sim->dead = true;
    keep_small(999, 999, 9000);
    CHECK(state(999, 999, ThumbSize::grid) == State::absent);
    CHECK_FALSE(writing());
}

// ---- Préparation d'un fichier par tranches (thumb_work) ----

namespace {

struct FakeUsb {
    bool opens = true, reads = true, has_image = true;
    int image_reads = 0; ///< tranches d'image lues
    bool image_damaged = false; ///< métadonnées lisibles, vignette abîmée
} usb;

struct FakeSource {
    enum class Step : uint8_t { more,
        done,
        no_image,
        unreadable };
    FakeSource(size_t, std::span<thumb::Cell>) {}
    int calls = 0;
    bool begin(const char *) { return usb.opens; }
    Step infos(uint32_t, print_info::FileInfo &out) {
        out.seconds = 77;
        return !usb.reads ? Step::unreadable : ++calls % 3 ? Step::more
                                                           : Step::done;
    }
    Step image(ThumbSize size, uint32_t, Sink &out) {
        if (usb.image_damaged) {
            return Step::unreadable;
        }
        if (!usb.reads || !usb.has_image) {
            return usb.reads ? Step::no_image : Step::unreadable;
        }
        ++usb.image_reads;
        const auto part = image_part(size);
        return !out.write(std::as_bytes(std::span(part))) ? Step::unreadable : ++calls % 3 ? Step::more
                                                                                           : Step::done;
    }
    static std::vector<uint8_t> image_part(ThumbSize size) { return ::image(uint32_t(size) + 50, 900); }
};

using TestWork = thumb_prep::Work<FakeSource>;
std::vector<uint8_t> whole(ThumbSize size) {
    auto all = FakeSource::image_part(size);
    const auto part = all;
    all.insert(all.end(), part.begin(), part.end());
    all.insert(all.end(), part.begin(), part.end());
    return all;
}
TestWork::Result prepare(uint32_t key, bool big, bool give_up = false, int stop_after = 1000) {
    TestWork w(1024, {});
    w.key = key;
    w.time = 10;
    w.big = big;
    w.give_up = give_up;
    for (int i = 0; i < stop_after && w.result == TestWork::Result::more; ++i) {
        w.slice(0);
    }
    return w.result;
}

} // namespace

TEST_CASE("thumb_work : un fichier préparé par tranches, puis plus rien à lire") {
    fresh();
    usb = {};
    CHECK(prepare(1, false) == TestWork::Result::done);
    CHECK(prepare(1, true) == TestWork::Result::done);
    print_info::FileInfo info;
    CHECK(state(1, 10, ThumbSize::grid, &info) == State::ready);
    CHECK(info.seconds == 77);
    for (const ThumbSize size : { ThumbSize::grid, ThumbSize::printing, ThumbSize::home }) {
        CHECK(shows(1, 10, size, whole(size)));
    }
    const int reads = usb.image_reads;
    CHECK(prepare(1, false) == TestWork::Result::done);
    CHECK(prepare(1, true) == TestWork::Result::done);
    CHECK(usb.image_reads == reads);
}

TEST_CASE("thumb_work : arrêté à n'importe quelle tranche (départ d'impression), repris ensuite") {
    for (const bool big : { false, true }) {
        for (int stop = 0; stop < 12; ++stop) {
            fresh();
            usb = {};
            const bool finished = prepare(1, big, false, stop) == TestWork::Result::done;
            CHECK((state(1, 10, big ? ThumbSize::home : ThumbSize::grid) == State::ready) == finished);
            CHECK(prepare(1, big) == TestWork::Result::done);
            CHECK(shows(1, 10, big ? ThumbSize::home : ThumbSize::grid, whole(big ? ThumbSize::home : ThumbSize::grid)));
        }
    }
    CHECK(std::ranges::find(used, true) == used.end()); // aucun fichier laissé ouvert
}

TEST_CASE("thumb_work : pas de vignette, fichier abîmé, clé muette, flash en panne") {
    fresh();
    usb = { .has_image = false };
    CHECK(prepare(1, true) == TestWork::Result::done); // la grande image demandée d'abord : le petit fichier le dit
    CHECK(state(1, 10, ThumbSize::home) == State::no_image);

    usb = { .reads = false };
    CHECK(prepare(2, false) == TestWork::Result::unreadable);
    CHECK(state(2, 10, ThumbSize::grid) == State::absent); // un seul échec ne condamne pas le fichier
    CHECK(prepare(2, false, true) == TestWork::Result::done);
    CHECK(state(2, 10, ThumbSize::grid) == State::no_image);

    // Seule la vignette est abîmée : l'icône à sa place, mais la durée et les matières restent (audit du 25/12, B11)
    usb = { .image_damaged = true };
    CHECK(prepare(5, false) == TestWork::Result::unreadable);
    CHECK(prepare(5, false, true) == TestWork::Result::done);
    print_info::FileInfo info;
    CHECK(state(5, 10, ThumbSize::grid, &info) == State::no_image);
    CHECK(info.seconds == 77);

    usb = { .opens = false };
    CHECK(prepare(3, false) == TestWork::Result::unreadable);
    CHECK(prepare(3, false, true) == TestWork::Result::done);
    CHECK(state(3, 10, ThumbSize::grid) == State::absent); // la clé ne répond pas : le fichier n'y est pour rien

    usb = {};
    sim->dead = true;
    CHECK(prepare(4, false) == TestWork::Result::refused);
    sim->dead = false;
    CHECK(prepare(4, false) == TestWork::Result::done);
}

TEST_CASE("thumb_prep : chaque fichier a ses deux tours, le premier d'abord en entier") {
    for (int n = 1; n <= 24; ++n) {
        std::set<std::pair<int, bool>> seen;
        for (int i = 0; i < 2 * n; ++i) {
            const auto t = thumb_prep::turn(i, n);
            CHECK(t.file < n);
            seen.insert({ t.file, t.big });
        }
        CHECK(int(seen.size()) == 2 * n);
    }
    CHECK(thumb_prep::turn(1, 5).big);
    CHECK(thumb_prep::turn(1, 5).file == 0);
    CHECK_FALSE(thumb_prep::turn(5, 5).big);
}
