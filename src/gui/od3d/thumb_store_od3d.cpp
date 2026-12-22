/// @file
#include "thumb_store_od3d.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace od3d::thumb_store {

namespace {

    using Path = std::array<char, 32>; // « /system/od3d_vign/0123abcd »

    Path path_of(uint32_t key) {
        Path p;
        snprintf(p.data(), p.size(), "%s/%08lx", dir, static_cast<unsigned long>(key));
        return p;
    }

    bool broken = false; ///< une écriture a échoué (flash pleine ?) : plus rien n'est gardé jusqu'au redémarrage
    int files = -1; ///< fichiers du dossier, compté à la première écriture

    /// Compte les fichiers gardés (crée le dossier au besoin)
    int count_files() {
        DIR *d = opendir(dir);
        if (!d) {
            mkdir(dir, 0777);
            return 0;
        }
        int n = 0;
        while (const dirent *e = readdir(d)) {
            n += e->d_name[0] != '.';
        }
        closedir(d);
        return n;
    }

    /// Les dernières clés lues ou écrites : leurs fichiers ne sont pas chassés (H13-2 : la vignette qu'on vient de voir)
    std::array<uint32_t, 8> recent {};
    uint8_t recent_next = 0;

    void touch(uint32_t key) {
        if (std::ranges::find(recent, key) == recent.end()) {
            recent[recent_next++ % recent.size()] = key;
        }
    }

    /// Efface un fichier gardé autre que keep et que les dernières clés vues (le premier du dossier) ; false : aucun effacé
    bool drop_one(const char *keep) {
        DIR *d = opendir(dir);
        if (!d) {
            return false;
        }
        std::array<char, 64> victim {};
        while (const dirent *e = readdir(d)) {
            if (e->d_name[0] != '.' && strcmp(e->d_name, keep) != 0
                && std::ranges::find(recent, uint32_t(strtoul(e->d_name, nullptr, 16))) == recent.end()) {
                snprintf(victim.data(), victim.size(), "%s/%s", dir, e->d_name);
                break;
            }
        }
        closedir(d);
        if (victim[0] && unlink(victim.data()) == 0) {
            --files;
            return true;
        }
        return false;
    }

    bool write_all(int fd, const void *data, size_t size) {
        return ::write(fd, data, size) == ssize_t(size);
    }

} // namespace

Entry::Entry(uint32_t key) {
    const Path p = path_of(key);
    fd = ::open(p.data(), O_RDONLY);
    if (fd < 0) {
        return;
    }
    touch(key);
    struct stat st;
    if (::fstat(fd, &st) != 0 || ::read(fd, &header, sizeof(header)) != ssize_t(sizeof(header)) || !valid(header, key, size_t(st.st_size))
        || ::read(fd, &file_info, sizeof(file_info)) != ssize_t(sizeof(file_info))) {
        ::close(fd);
        fd = -1; // abîmé ou incomplet (coupure pendant l'écriture) : comme absent, réécrit à la prochaine lecture de la clé
        return;
    }
    for (auto &type : file_info.types) {
        type.back() = '\0'; // un fichier abîmé ne fait pas lire au-delà
    }
    left = header.image_len;
}

Entry::~Entry() {
    if (fd >= 0) {
        ::close(fd);
    }
}

WritableBytes Entry::read(WritableBytes buffer) {
    if (fd < 0 || left == 0) {
        return buffer.first(0);
    }
    const ssize_t n = ::read(fd, buffer.data(), std::min<size_t>(buffer.size(), left));
    if (n <= 0) {
        left = 0;
        return buffer.first(0);
    }
    left -= n;
    return buffer.first(size_t(n));
}

bool exists(uint32_t key) {
    const Path p = path_of(key);
    struct stat st;
    return ::stat(p.data(), &st) == 0;
}

void save(uint32_t key, const print_info::FileInfo &info, AbstractByteReader *image) {
    if (broken) {
        return;
    }
    if (files < 0) {
        files = count_files();
    }
    const Path p = path_of(key);
    touch(key);
    const bool replacing = exists(key);
    if (!replacing && files >= int(max_files)) {
        drop_one(p.data() + strlen(dir) + 1);
    }
    const int fd = ::open(p.data(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        broken = true;
        return;
    }
    Header header;
    header.key = key;
    bool ok = write_all(fd, &header, sizeof(header)) && write_all(fd, &info, sizeof(info));
    if (ok && image) {
        std::array<std::byte, 256> chunk;
        for (WritableBytes got = image->read(chunk); ok && !got.empty(); got = image->read(chunk)) {
            ok = write_all(fd, got.data(), got.size());
            header.image_len += got.size();
        }
        // La longueur à sa place dans l'en-tête : un fichier coupé avant ce point reste invalide (valid())
        ok = ok && ::lseek(fd, offsetof(Header, image_len), SEEK_SET) == off_t(offsetof(Header, image_len))
            && write_all(fd, &header.image_len, sizeof(header.image_len));
    }
    ok = ::close(fd) == 0 && ok; // la LittleFS écrit tout à la fermeture
    if (!ok) {
        unlink(p.data());
        broken = true;
        return;
    }
    files += replacing ? 0 : 1;
}

void forget_all() {
    recent = {}; // audit du 22/12, n° 80 : les dernières vues partent aussi
    while (drop_one("")) {
    }
    files = -1; // recompté à la prochaine écriture
}

} // namespace od3d::thumb_store
