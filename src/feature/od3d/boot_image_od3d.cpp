/// @file
#include "boot_image_od3d.hpp"

#include <buddy/filesystem.hpp>
#include <display.hpp>
#include <utils/abstract_byte_reader.hpp>

#include <cerrno>
#include <cstdio>
#include <sys/stat.h>

namespace od3d::boot_image {

namespace {

    /// Fichier fermé à la sortie ; sans tampon de newlib (le tas reste libre, nos lectures sont déjà par blocs)
    class File {
    public:
        File(const char *name, const char *mode)
            : f(fopen(name, mode)) {
            if (f) {
                setvbuf(f, nullptr, _IONBF, 0);
            }
        }
        ~File() {
            close();
        }
        bool close() {
            const bool ok = !f || fclose(f) == 0;
            f = nullptr;
            return ok;
        }
        explicit operator bool() const { return f; }
        size_t read(std::span<std::byte> b) { return fread(b.data(), 1, b.size(), f); }
        bool write(std::span<const std::byte> b) { return fwrite(b.data(), 1, b.size(), f) == b.size(); }
        bool rewind() { return fseek(f, 0, SEEK_SET) == 0; }

    private:
        FILE *f;
    };

    class Reader final : public AbstractByteReader {
    public:
        explicit Reader(File &file)
            : file(file) {}
        WritableBytes read(WritableBytes buffer) override {
            return { buffer.data(), file.read({ buffer.data(), buffer.size() }) };
        }

    private:
        File &file;
    };

    size_t file_size(const char *name) {
        struct stat st;
        return stat(name, &st) == 0 ? size_t(st.st_size) : 0;
    }

    /// En-tête puis flux complet d'un fichier enregistré
    Check check_file(const char *name) {
        File f(name, "rb");
        std::array<std::byte, header_bytes> h;
        if (!f || f.read(h) != h.size()) {
            return Check::missing;
        }
        if (const Check c = check_header(h, file_size(name)); c != Check::ok) {
            return c;
        }
        return check_stream([&f](std::span<std::byte> b) { return f.read(b); });
    }

} // namespace

bool present() {
    return file_size(path) != 0;
}

bool draw() {
    // Vérifiée en entier à l'importation, écrite par un renommage : ici l'en-tête suffit (le démarrage reste rapide)
    File f(path, "rb");
    std::array<std::byte, header_bytes> h;
    if (!f || f.read(h) != h.size() || check_header(h, file_size(path)) != Check::ok || !f.rewind()) {
        return false;
    }
    Reader reader(f);
    display::draw_img({ 0, 0 }, reader); // lit l'en-tête puis décode en flux (tampon de l'écran, rien sur le tas)
    return true;
}

Check import_from_usb() {
    const size_t bytes = file_size(usb_path);
    File in(usb_path, "rb");
    std::array<std::byte, 512> buffer;
    if (!in) {
        return Check::missing;
    }
    if (const size_t got = in.read(std::span(buffer).first<header_bytes>()); got != header_bytes) {
        return Check::not_qoi;
    }
    if (const Check c = check_header(std::span(buffer).first<header_bytes>(), bytes); c != Check::ok) {
        return c;
    }
    if (filesystem_get_free_space(path) < bytes + 32 * 1024) { // marge : LittleFS a besoin de blocs libres pour écrire
        return Check::no_space;
    }

    // Copie dans un fichier temporaire, vérifiée, puis renommée : l'image précédente reste jusqu'au bout
    const bool copied = [&] {
        File out(tmp_path, "wb");
        if (!out || !in.rewind()) {
            return false;
        }
        for (size_t got; (got = in.read(buffer)) != 0;) {
            if (!out.write(std::span(buffer).first(got))) {
                return false;
            }
        }
        return out.close();
    }();
    Check c = copied ? check_file(tmp_path) : Check::write_failed;
    if (c == Check::missing) {
        c = Check::write_failed; // le fichier écrit ne se relit pas
    }
    if (c != Check::ok || ::rename(tmp_path, path) != 0) {
        ::remove(tmp_path);
        return c != Check::ok ? c : Check::write_failed;
    }
    return Check::ok;
}

bool remove() {
    return ::remove(path) == 0 || errno == ENOENT;
}

} // namespace od3d::boot_image
