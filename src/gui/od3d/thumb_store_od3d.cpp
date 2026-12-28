/// @file
#include "thumb_store_od3d.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace od3d {
bool draw_thumb(AbstractByteReader &kept, Rect16 at, uint16_t grey_rows, uint16_t first, uint16_t rows, const ThumbTint &tint); // thumb_source_od3d.hpp, qui amène le lecteur de G-code
}

namespace od3d::thumb_store {

namespace {

    using KeptPath = std::array<char, 40>; // « /system/od3d_vign/p/67693f2c0123abcd »

    KeptPath folder(bool big) {
        KeptPath p;
        snprintf(p.data(), p.size(), "%s/%c", dir, big ? 'g' : 'p');
        return p;
    }

    /// La date d'abord : la LittleFS range par nom, le premier du dossier est le plus ancien
    KeptPath kept_path(uint32_t key, uint32_t time, bool big) {
        KeptPath p;
        snprintf(p.data(), p.size(), "%s/%c/%08lx%08lx", dir, big ? 'g' : 'p', static_cast<unsigned long>(time), static_cast<unsigned long>(key));
        return p;
    }

    std::atomic<bool> is_writing = false;
    struct Writing {
        Writing() { is_writing = true; }
        ~Writing() { is_writing = false; }
    };

    std::array<int16_t, 2> kept_count { -1, -1 }; ///< fichiers de p/ et g/, comptés à la première écriture

    int count(bool big) {
        DIR *d = opendir(folder(big).data());
        if (!d) {
            return 0;
        }
        int n = 0;
        while (const dirent *e = readdir(d)) {
            n += e->d_name[0] != '.';
        }
        closedir(d);
        return n;
    }

    enum class Dropped : uint8_t { yes,
        newer,
        none };

    /// Efface le plus ancien fichier gardé hors de keep, s'il n'est pas plus récent que limit
    Dropped drop_oldest(bool big, std::span<const uint32_t> keep, uint32_t limit) {
        const KeptPath in = folder(big);
        DIR *d = opendir(in.data());
        if (!d) {
            return Dropped::none;
        }
        std::array<char, 64> victim {};
        Dropped found = Dropped::none;
        while (const dirent *e = readdir(d)) {
            if (e->d_name[0] == '.') {
                continue;
            }
            const uint64_t name = strtoull(e->d_name, nullptr, 16);
            if (std::ranges::find(keep, uint32_t(name)) != keep.end()) {
                continue;
            }
            if (uint32_t(name >> 32) > limit) {
                found = Dropped::newer;
                break;
            }
            snprintf(victim.data(), victim.size(), "%s/%.24s", in.data(), e->d_name);
            break;
        }
        closedir(d);
        if (victim[0] && unlink(victim.data()) == 0) {
            --kept_count[big];
            return Dropped::yes;
        }
        return found;
    }

    /// Un fichier gardé, ouvert sur son image
    class Kept final : public AbstractByteReader {
    public:
        Kept(uint32_t key, uint32_t time, ThumbSize size, print_info::FileInfo *info)
            : fd(::open(kept_path(key, time, size != ThumbSize::grid).data(), O_RDONLY)) {
            const bool big = size != ThumbSize::grid;
            struct stat st;
            Footer f;
            if (fd < 0 || ::fstat(fd, &st) != 0 || size_t(st.st_size) < sizeof(f) || !at(st.st_size - sizeof(f)) || !get(&f, sizeof(f))
                || !valid(f, key, big, size_t(st.st_size))) {
                return;
            }
            if (info && !big) {
                if (!at(0) || !get(info, sizeof(*info))) {
                    return;
                }
                for (auto &type : info->types) {
                    type.back() = '\0'; // un fichier abîmé ne fait pas lire au-delà
                }
            }
            left = f.len[size == ThumbSize::home];
            ok = info && !big ? true : at(f.info_size + (size == ThumbSize::home ? f.len[0] : 0));
        }
        ~Kept() {
            if (fd >= 0) {
                ::close(fd);
            }
        }
        Kept(const Kept &) = delete;
        Kept &operator=(const Kept &) = delete;

        WritableBytes read(WritableBytes buffer) override {
            const ssize_t n = ::read(fd, buffer.data(), std::min<size_t>(buffer.size(), left));
            left = n > 0 ? left - n : 0;
            return buffer.first(n > 0 ? size_t(n) : 0);
        }

        bool ok = false;
        uint32_t left = 0; ///< octets de l'image pas encore lus

    private:
        bool at(uint32_t pos) { return ::lseek(fd, pos, SEEK_SET) == off_t(pos); }
        bool get(void *to, size_t size) { return ::read(fd, to, size) == ssize_t(size); }
        int fd;
    };

} // namespace

bool writing() {
    return is_writing;
}

State state(uint32_t key, uint32_t time, ThumbSize size, print_info::FileInfo *info) {
    if (const Kept kept(key, time, size, info); kept.ok) {
        return kept.left ? State::ready : State::no_image;
    }
    // Pas de grand fichier : le petit sait si le G-code n'a pas de vignette
    return size != ThumbSize::grid && state(key, time, ThumbSize::grid) == State::no_image ? State::no_image : State::absent;
}

bool draw(uint32_t key, uint32_t time, ThumbSize size, Rect16 at, uint16_t grey_rows, uint16_t first, uint16_t rows, const ThumbTint &tint) {
    Kept kept(key, time, size, nullptr);
    return kept.ok && kept.left && draw_thumb(kept, at, grey_rows, first, rows, tint);
}

Writer::~Writer() {
    if (fd >= 0) {
        ::close(fd); // sans fin, donc ignoré (valid) ; pas effacé : cela peut être le fil de l'interface, au départ d'une impression
    }
}

Writer::Open Writer::open(uint32_t key, uint32_t file_time, const print_info::FileInfo *info, std::span<const uint32_t> keep) {
    const Writing guard;
    const bool big = !info;
    footer = { .key = key, .info_size = big ? 0 : uint32_t(sizeof(*info)) };
    time = file_time;
    image = 0;
    if (kept_count[big] < 0) {
        kept_count[big] = count(big);
    }
    const KeptPath path = kept_path(key, time, big);
    struct stat st;
    const bool replacing = ::stat(path.data(), &st) == 0;
    if (!replacing && kept_count[big] >= max_kept(big)) {
        const bool wanted = std::ranges::find(keep, key) != keep.end();
        if (drop_oldest(big, keep, wanted ? UINT32_MAX : time) == Dropped::newer) {
            return Open::older;
        }
    }
    fd = ::open(path.data(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        cancel(errno == ENOSPC);
        return Open::error;
    }
    kept_count[big] += !replacing;
    if (info && ::write(fd, info, sizeof(*info)) != ssize_t(sizeof(*info))) {
        cancel(errno == ENOSPC);
        return Open::error;
    }
    return Open::ok;
}

bool Writer::write(std::span<const std::byte> bytes) {
    const Writing guard;
    if (fd >= 0 && ::write(fd, bytes.data(), bytes.size()) == ssize_t(bytes.size())) {
        footer.len[image] += bytes.size();
        return true;
    }
    if (fd >= 0) {
        cancel(errno == ENOSPC);
    }
    return false;
}

bool Writer::commit() {
    const Writing guard;
    // La LittleFS ne montre le contenu qu'à la fermeture : une coupure avant laisse un fichier vide
    if (::write(fd, &footer, sizeof(footer)) == ssize_t(sizeof(footer)) && ::close(std::exchange(fd, -1)) == 0) {
        return true;
    }
    cancel(errno == ENOSPC);
    return false;
}

void Writer::cancel(bool full) {
    const Writing guard;
    const bool big = !footer.info_size;
    if (fd >= 0) {
        ::close(std::exchange(fd, -1));
    }
    unlink(kept_path(footer.key, time, big).data());
    kept_count[big] = -1; // recompté : on ne sait pas ce qui est resté
    for (int i = 0; full && i < 4; ++i) {
        drop_oldest(big, {}, UINT32_MAX);
    }
}

void startup(void (*metadata_max)(uint32_t bytes)) {
    bool cleaning = false;
    while (DIR *d = opendir(dir)) {
        std::array<char, 64> old {};
        while (const dirent *e = readdir(d)) {
            if (e->d_name[0] != '.' && !(e->d_type & DT_DIR)) {
                snprintf(old.data(), old.size(), "%s/%.24s", dir, e->d_name);
                break;
            }
        }
        closedir(d);
        if (old[0] && !std::exchange(cleaning, true)) {
            metadata_max(4096);
        }
        if (!old[0] || unlink(old.data()) != 0) {
            break;
        }
    }
    if (cleaning) {
        metadata_max(1024);
    }
    mkdir(dir, 0777);
    mkdir(folder(false).data(), 0777);
    mkdir(folder(true).data(), 0777);
}

void forget_all() {
    for (const bool big : { false, true }) {
        while (drop_oldest(big, {}, UINT32_MAX) == Dropped::yes) {
        }
        kept_count[big] = -1; // recompté à la prochaine écriture
    }
}

} // namespace od3d::thumb_store
