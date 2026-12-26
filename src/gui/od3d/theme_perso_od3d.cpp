/// @file
/// Thèmes personnels : format, vérification, rangement (theme_perso_od3d.hpp, doc/od3d/THEME_PERSO.md)
#include "theme_perso_od3d.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <new>
#include <sys/stat.h>
#include <unistd.h>

#ifndef N_
    #define N_(x) x
#endif

#ifdef UNITTESTS
    #define malloc_fallible malloc
#else
    #include <buddy/filesystem.hpp>
    #include <FreeRTOS.h>
    #include <heap.h>
#endif

namespace od3d::theme_perso {

namespace {

    namespace th = od3d::theme;

    struct Zone {
        int16_t x0, y0, x1, y1;
        uint8_t layer; ///< 0 illustration, 1 verre, 2 onglets, 3 verre sous la molette
        uint32_t ink; ///< 0 : l'accent
        uint8_t need10; ///< contraste demandé × 10
    };
    constexpr Zone zones[] = {
#define OD3D_THEME_ZONES
#include "theme_table_od3d.inc"
#undef OD3D_THEME_ZONES
    };

    constexpr int W = style::screen_w, H = style::screen_h;
    constexpr uint32_t art_header = 12;
    constexpr uint32_t max_row = W + (W + 127) / 128;
    constexpr size_t heap_reserve = 32 * 1024; ///< la place du TLS de Prusa Connect (theme_od3d.cpp)
    constexpr uint32_t free_margin = 64 * 1024; ///< LittleFS a besoin de blocs libres pour écrire et renommer
    constexpr Color text_muted = style::text_muted;

    // ---- Couleurs (comme utils/od3d/themes_od3d.py et theme_od3d_test.cpp) ----

    Color mix(Color a, Color b, int w) {
        w = std::clamp(w, 0, 256);
        const auto lerp = [&](int ca, int cb) { return uint8_t(ca + ((cb - ca) * w >> 8)); };
        return Color::from_rgb(lerp(a.r, b.r), lerp(a.g, b.g), lerp(a.b, b.b));
    }

    Color add(Color c, int dr, int dg, int db) {
        const auto up = [](int v, int d) { return uint8_t(std::clamp(v + d, 0, 255)); };
        return Color::from_rgb(up(c.r, dr), up(c.g, dg), up(c.b, db));
    }

    Color key_of(Color c) {
        return Color::from_rgb(c.r, c.g, uint8_t(c.b <= 251 ? c.b + 4 : c.b - 4));
    }

    float linear(int c6) { // canal à 6 bits, comme l'écran
        const float v = float(c6 & 0xFC) / 255.f;
        return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
    }

    float luminance(Color c) {
        return 0.2126f * linear(c.r) + 0.7152f * linear(c.g) + 0.0722f * linear(c.b);
    }

    float contrast(Color a, Color b) {
        float x = luminance(a), y = luminance(b);
        if (x < y) {
            std::swap(x, y);
        }
        return (x + 0.05f) / (y + 0.05f);
    }

    uint32_t u32(const uint8_t *p) {
        return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    }

    /// Texte UTF-8 de field (size octets) : terminé par 0 puis des 0, sans caractère de contrôle, encodage correct
    bool text_ok(const uint8_t *field, size_t size, bool may_be_empty) {
        const size_t len = strnlen(reinterpret_cast<const char *>(field), size);
        if (len == size || (len == 0 && !may_be_empty)) {
            return false;
        }
        for (size_t i = len; i < size; ++i) {
            if (field[i]) {
                return false;
            }
        }
        for (size_t i = 0; i < len;) {
            const uint8_t c = field[i];
            const size_t n = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2
                : (c & 0xF0) == 0xE0                          ? 3
                : (c & 0xF8) == 0xF0                          ? 4
                                                              : 0;
            if (!n || i + n > len || (n == 1 && (c < 0x20 || c == 0x7F)) || (n == 2 && c < 0xC2)) {
                return false;
            }
            for (size_t k = 1; k < n; ++k) {
                if ((field[i + k] & 0xC0) != 0x80) {
                    return false;
                }
            }
            i += n;
        }
        return true;
    }

    size_t heap_free() {
#ifdef UNITTESTS
        return SIZE_MAX / 2;
#else
        return xPortGetFreeHeapSize();
#endif
    }

    uint32_t free_space() {
#ifdef UNITTESTS
        return UINT32_MAX / 2;
#else
        return uint32_t(std::min<uint64_t>(filesystem_get_free_space(dir), UINT32_MAX / 2));
#endif
    }

    uint32_t file_size(const char *path) {
        struct stat st;
        return stat(path, &st) == 0 && st.st_size > 0 ? uint32_t(std::min<off_t>(st.st_size, UINT32_MAX / 2)) : 0;
    }

    /// Fichier ouvert en lecture, fermé à la sortie
    class File {
    public:
        explicit File(const char *path)
            : fd(::open(path, O_RDONLY)) {}
        ~File() {
            if (fd >= 0) {
                ::close(fd);
            }
        }
        File(const File &) = delete;
        File &operator=(const File &) = delete;
        explicit operator bool() const {
            return fd >= 0;
        }
        bool read_at(uint32_t at, void *to, size_t n) const {
            return ::lseek(fd, off_t(at), SEEK_SET) >= 0 && ::read(fd, to, n) == ssize_t(n);
        }
        bool seek(uint32_t at) const {
            return ::lseek(fd, off_t(at), SEEK_SET) >= 0;
        }
        bool read_on(void *to, size_t n) const {
            return ::read(fd, to, n) == ssize_t(n);
        }

    private:
        int fd;
    };

    /// Tampon de travail d'une vérification (au tas, rendu à la sortie ; 32 Ko gardés pour le TLS) : la pile de la tâche
    /// du réseau (4 Ko) n'en porte que l'adresse
    struct Work {
        uint8_t rgb[3 * 256];
        uint8_t line[W];
        uint8_t chunk[256];
        th::External theme;
        Sounds sounds;
    };

    /// Une image .art de w × h dans s : en-tête, table des lignes complète et cohérente, taille exacte. Avec check_zones,
    /// la luminance la plus forte de chaque zone de texte de l'accueil (Python : check_zones), comparée à son encre.
    bool check_art(const File &f, Section s, int w, int h, Work &work, const th::External *zones_of) {
        uint8_t head[art_header];
        if (s.size < art_header || !f.read_at(s.at, head, sizeof head)) {
            return false;
        }
        const uint32_t colors = head[10] | head[11] << 8;
        const uint32_t table = art_header + 3 * colors, data = table + 4 * uint32_t(h + 1);
        if (memcmp(head, "OD3A", 4) != 0 || head[4] != 2 || head[5] != 8 || (head[6] | head[7] << 8) != w || (head[8] | head[9] << 8) != h || colors == 0
            || colors > 256 || data > s.size || !f.read_on(work.rgb, 3 * colors)) {
            return false;
        }
        const uint32_t row_max = uint32_t(w) + uint32_t(w + 127) / 128;
        float worst[std::size(zones)] {};
        uint32_t prev = 0;
        for (int y = 0; y <= h; ++y) {
            uint32_t at;
            if (!f.read_at(s.at + table + 4 * uint32_t(y), &at, sizeof at) || (y == 0 && at != 0) || at < prev || at - prev > row_max) {
                return false;
            }
            if (y > 0 && zones_of) {
                // La ligne y - 1, décodée au fil de l'eau
                th::Unpack unpack(work.line, w);
                if (!f.seek(s.at + data + prev)) {
                    return false;
                }
                for (uint32_t left = at - prev; left;) {
                    const size_t n = std::min<uint32_t>(left, sizeof work.chunk);
                    if (!f.read_on(work.chunk, n)) {
                        return false;
                    }
                    unpack.feed(work.chunk, n);
                    left -= n;
                }
                unpack.finish();
                const style::Palette &p = zones_of->palette;
                for (size_t z = 0; z < std::size(zones); ++z) {
                    const Zone &zone = zones[z];
                    if (y - 1 < zone.y0 || y - 1 >= zone.y1) {
                        continue;
                    }
                    for (int x = zone.x0; x < zone.x1 && x < w; ++x) {
                        const uint8_t *c = work.rgb + 3 * (work.line[x] < colors ? work.line[x] : 0);
                        Color shown = Color::from_rgb(c[0], c[1], c[2]);
                        switch (zone.layer) {
                        case 1:
                            shown = mix(shown, p.surface, th::glass_weight);
                            break;
                        case 2:
                            shown = mix(shown, p.tab_bar, th::tabs_weight);
                            break;
                        case 3:
                            shown = mix(shown, style::lighter(p.surface), th::glass_weight);
                            break;
                        }
                        worst[z] = std::max(worst[z], luminance(shown));
                    }
                }
            }
            prev = at;
        }
        if (data + prev != s.size) {
            return false;
        }
        if (zones_of) {
            for (size_t z = 0; z < std::size(zones); ++z) {
                const Color ink = zones[z].ink ? Color::from_raw(zones[z].ink) : zones_of->palette.accent;
                if ((luminance(ink) + 0.05f) / (worst[z] + 0.05f) * 10 < zones[z].need10) {
                    return false;
                }
            }
        }
        return true;
    }

    std::atomic<bool> storing = false; ///< un rangement à la fois (interface et réseau)

    class Busy {
    public:
        Busy()
            : took(!storing.exchange(true)) {}
        ~Busy() {
            if (took) {
                storing = false;
            }
        }
        bool took;
    };

} // namespace

const char *code(Error e) {
    static constexpr const char *codes[] = { "ok", "too_small", "too_big", "bad_magic", "bad_version", "bad_size", "bad_crc", "bad_layout", "bad_name",
        "bad_category", "low_contrast", "bad_colors", "bad_art", "bad_tile", "bad_boot", "bad_sounds", "low_contrast_image", "full_count", "full_space",
        "no_space", "write_failed", "read_failed", "busy", "not_found" };
    static_assert(std::size(codes) == size_t(Error::count));
    return codes[std::min(size_t(e), std::size(codes) - 1)];
}

const char *message(Error e) {
    switch (e) {
    case Error::ok:
        return N_("Theme added");
    case Error::too_small:
    case Error::magic:
    case Error::version:
    case Error::size:
    case Error::layout:
        return N_("Not a theme file, or made for another firmware version");
    case Error::too_big:
        return N_("Theme file too big (400 kB at most)");
    case Error::crc:
        return N_("Damaged theme file (checksum)");
    case Error::name:
    case Error::category:
        return N_("Theme name or category not readable");
    case Error::contrast:
        return N_("Text would be hard to read: darken the background or the cards");
    case Error::colors:
        return N_("Background and cards are too close");
    case Error::art:
    case Error::tile:
    case Error::boot:
        return N_("Damaged image in the theme");
    case Error::sounds:
        return N_("Damaged sounds in the theme");
    case Error::text_zone:
        return N_("Image too bright under the home screen texts");
    case Error::full_count:
        return N_("32 themes already: delete one first");
    case Error::full_space:
        return N_("Themes take 2 MB already: delete one first");
    case Error::no_space:
        return N_("Printer memory full");
    case Error::write:
        return N_("Could not store the theme");
    case Error::read:
        return N_("File unreadable: is the USB drive plugged in?");
    case Error::busy:
        return N_("Another theme is being stored, try again");
    case Error::not_found:
    case Error::count:
        break;
    }
    return N_("Theme not found");
}

uint32_t crc32(uint32_t crc, const uint8_t *p, size_t n) {
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        for (int k = 0; k < 8; ++k) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
        }
    }
    return ~crc;
}

uint32_t id_of(const Header &h) {
    const uint8_t zero = 0;
    uint32_t crc = crc32(0, reinterpret_cast<const uint8_t *>(h.name.data()), strnlen(h.name.data(), h.name.size()));
    crc = crc32(crc, &zero, 1);
    return crc32(crc, reinterpret_cast<const uint8_t *>(h.category.data()), strnlen(h.category.data(), h.category.size()));
}

Error parse_header(std::span<const uint8_t, header_size> h, uint32_t file_size, Header &out) {
    if (file_size < header_size) {
        return Error::too_small;
    }
    if (file_size > max_file_size) {
        return Error::too_big;
    }
    if (memcmp(h.data(), "OD3T", 4) != 0) {
        return Error::magic;
    }
    if (h[4] != 1) {
        return Error::version;
    }
    if (u32(&h[8]) != file_size || (h[6] | h[7] << 8) != header_size) {
        return Error::size;
    }
    out = {};
    out.file_size = file_size;
    out.crc = u32(&h[12]);
    if (!text_ok(&h[16], name_size, false)) {
        return Error::name;
    }
    if (!text_ok(&h[48], category_size, true)) {
        return Error::category;
    }
    memcpy(out.name.data(), &h[16], name_size);
    memcpy(out.category.data(), &h[48], category_size);
    for (size_t i = 0; i < color_count; ++i) {
        out.colors[i] = Color::from_rgb(h[72 + 3 * i], h[73 + 3 * i], h[74 + 3 * i]);
    }
    const uint8_t options = h[87];
    if (h[5] != 0 || (options & ~1u) || std::any_of(&h[91], &h[96], [](uint8_t b) { return b != 0; }) || (!(options & 1) && (h[88] | h[89] | h[90]))) {
        return Error::layout;
    }
    if (options & 1) {
        out.led = Color::from_rgb(h[88], h[89], h[90]);
    }
    Section *sections[] = { &out.art, &out.tile, &out.boot, &out.sounds };
    for (size_t i = 0; i < std::size(sections); ++i) {
        Section &s = *sections[i];
        s = { u32(&h[96 + 8 * i]), u32(&h[100 + 8 * i]) };
        if (s.size == 0 ? s.at != 0 : (s.at < header_size || s.at > file_size || s.size > file_size - s.at)) {
            return Error::layout;
        }
        for (size_t k = 0; k < i; ++k) {
            const Section &o = *sections[k];
            if (s.size && o.size && s.at < o.at + o.size && o.at < s.at + s.size) {
                return Error::layout;
            }
        }
    }
    return Error::ok;
}

Error make_theme(const Header &h, th::External &out) {
    const Color black = Color::from_rgb(0, 0, 0), white = Color::from_rgb(255, 255, 255);
    const Color accent_c = h.colors[accent], top = h.colors[page_top], bottom = h.colors[page_bottom], surface_c = h.colors[surface];
    style::Palette &p = out.palette;
    const Color screen = mix(top, bottom, 128);
    p.screen = screen;
    p.tab_bar = h.colors[tab_bar];
    p.surface = surface_c;
    p.secondary = add(surface_c, 10, 11, 12);
    p.tile = add(surface_c, 14, 15, 17);
    p.line = add(surface_c, 20, 21, 23);
    p.thumb_back = mix(screen, surface_c, 140);
    p.accent = accent_c;
    p.on_accent = contrast(black, accent_c) >= contrast(white, accent_c) ? black : white;
    p.accent_focus = mix(accent_c, contrast(white, accent_c) < 1.9f ? black : white, 64); // DES-6 : un accent clair s'assombrit pour se distinguer
    p.choice = mix(screen, accent_c, 36);
    p.grid = add(p.thumb_back, 10, 12, 12);
    p.crosshair = mix(p.thumb_back, accent_c, 115);
    p.veil = mix(black, screen, 115);
    p.canvas = key_of(screen);
    p.glass = key_of(surface_c);
    p.glass_focus = key_of(style::lighter(surface_c));
    p.warning = style::alert(accent_c);
    out.page_top = top;
    out.page_bottom = bottom;
    out.name = h.name;
    out.name.back() = '\0';

    // Lisibilité (comme nos thèmes, theme_od3d_test.cpp) : textes estompés sur le fond, les cartes et la barre ; accent
    // sur les cartes et le haut du fond ; texte posé sur l'accent
    if (contrast(text_muted, top) < 4.5f || contrast(text_muted, bottom) < 4.5f || contrast(text_muted, surface_c) < 4.5f || contrast(text_muted, p.tab_bar) < 4.5f
        || contrast(accent_c, surface_c) < 4.5f || contrast(accent_c, top) < 4.5f || contrast(p.on_accent, accent_c) < 4.5f) {
        return Error::contrast;
    }
    // Les couleurs clés diffèrent entre elles et de toute autre couleur de la palette ou de texte (sinon un élément
    // prendrait l'illustration à tort)
    const Color keys[] = { p.canvas, p.glass, p.glass_focus, p.tab_bar, p.screen };
    const Color others[] = { p.surface, p.secondary, p.tile, p.line, p.thumb_back, p.accent, p.on_accent, p.accent_focus, p.choice, p.grid, p.crosshair, p.veil,
        style::text, style::text_strong, style::text_muted, style::text_soft, style::text_faint, p.warning, style::danger };
    for (size_t a = 0; a < std::size(keys); ++a) {
        for (size_t b = a + 1; b < std::size(keys); ++b) {
            if ((keys[a].raw & 0xFCFCFC) == (keys[b].raw & 0xFCFCFC)) {
                return Error::colors;
            }
        }
        for (const Color o : others) {
            if ((keys[a].raw & 0xFCFCFC) == (o.raw & 0xFCFCFC)) {
                return Error::colors;
            }
        }
    }
    return Error::ok;
}

Error parse_sounds(std::span<const uint8_t> in, Sounds &out) {
    out = {};
    size_t p = 0, n = 0;
    for (size_t c = 0; c < cues; ++c) {
        if (p >= in.size()) {
            return Error::sounds;
        }
        const size_t count = in[p++];
        if (count > max_cue_notes || n + count > max_notes || in.size() - p < 4 * count) {
            return Error::sounds;
        }
        uint32_t total_ms = 0;
        for (size_t k = 0; k < count; ++k, p += 4) {
            const uint16_t hz = uint16_t(in[p] | in[p + 1] << 8), ms = uint16_t(in[p + 2] | in[p + 3] << 8);
            if ((hz && (hz < 100 || hz > 8000)) || ms == 0 || ms > 2000) {
                return Error::sounds;
            }
            total_ms += ms;
            out.notes[n++] = { hz, ms };
        }
        if (total_ms > 4000) {
            return Error::sounds;
        }
        out.at[c + 1] = uint8_t(n);
    }
    return p == in.size() ? Error::ok : Error::sounds;
}

void slot_path(uint8_t slot, std::span<char> out) {
    snprintf(out.data(), out.size(), "%s/od3d_theme_%02u.t", dir, unsigned(slot));
}

Error check_file(const char *path, Header &out) {
    const uint32_t size = file_size(path);
    File f(path);
    std::array<uint8_t, header_size> h;
    if (!f || size < header_size) {
        return f ? Error::too_small : Error::read;
    }
    if (size > max_file_size) {
        return Error::too_big;
    }
    if (!f.read_at(0, h.data(), h.size())) {
        return Error::read;
    }
    if (const Error e = parse_header(h, size, out); e != Error::ok) {
        return e;
    }
    if (heap_free() < sizeof(Work) + heap_reserve) {
        return Error::busy;
    }
    void *block = malloc_fallible(sizeof(Work));
    if (!block) {
        return Error::busy;
    }
    Work *work = new (block) Work;
    const Error e = [&] {
        // La somme d'abord : tout le reste lit des octets sûrs
        uint32_t crc = 0;
        if (!f.seek(16)) {
            return Error::read;
        }
        for (uint32_t at = 16; at < size;) {
            const size_t n = std::min<uint32_t>(size - at, sizeof work->chunk);
            if (!f.read_on(work->chunk, n)) {
                return Error::read;
            }
            crc = crc32(crc, work->chunk, n);
            at += n;
        }
        if (crc != out.crc) {
            return Error::crc;
        }
        if (const Error c = make_theme(out, work->theme); c != Error::ok) {
            return c;
        }
        if (out.art.size && !check_art(f, out.art, W, H, *work, nullptr)) {
            return Error::art;
        }
        if (out.art.size && !check_art(f, out.art, W, H, *work, &work->theme)) {
            return Error::text_zone;
        }
        if (out.tile.size && (out.tile.size > 32 * 1024 || !check_art(f, out.tile, th::tile_w, th::tile_h, *work, nullptr))) {
            return Error::tile;
        }
        if (out.boot.size && !check_art(f, out.boot, W, H, *work, nullptr)) {
            return Error::boot;
        }
        if (out.sounds.size) {
            if (out.sounds.size > 1 + cues * (1 + 4 * max_cue_notes) || !f.read_at(out.sounds.at, work->rgb, out.sounds.size)
                || parse_sounds(std::span<const uint8_t>(work->rgb, out.sounds.size), work->sounds) != Error::ok) {
                return Error::sounds;
            }
        }
        return Error::ok;
    }();
    work->~Work();
    free(block);
    return e;
}

bool read_slot(uint8_t slot, Header &out) {
    char path[96];
    slot_path(slot, path);
    const uint32_t size = file_size(path);
    if (size < header_size) {
        return false; // vide : pas cherché une seconde fois pour l'ouvrir
    }
    File f(path);
    std::array<uint8_t, header_size> h;
    th::External theme;
    return f && f.read_at(0, h.data(), h.size()) && parse_header(h, size, out) == Error::ok && make_theme(out, theme) == Error::ok;
}

uint32_t stored_slots() {
    static_assert(slots <= 32);
    uint32_t mask = 0;
    for (uint8_t s = 0; s < slots; ++s) {
        char path[96];
        slot_path(s, path);
        mask |= uint32_t(file_size(path) != 0) << s;
    }
    return mask;
}

std::optional<uint8_t> find(uint32_t id) {
    Header h;
    for (uint8_t s = 0; s < slots; ++s) {
        if (read_slot(s, h) && id_of(h) == id) {
            return s;
        }
    }
    return std::nullopt;
}

uint32_t used(uint8_t *count) {
    uint32_t total = 0;
    uint8_t n = 0;
    for (uint8_t s = 0; s < slots; ++s) {
        char path[96];
        slot_path(s, path);
        if (const uint32_t size = file_size(path)) {
            total += size;
            ++n;
        }
    }
    if (count) {
        *count = n;
    }
    return total;
}

uint32_t disk_room() {
    const uint32_t space = free_space();
    return space > free_margin ? space - free_margin : 0;
}

uint32_t room() {
    const uint32_t taken = used();
    return std::min(budget > taken ? budget - taken : 0, disk_room());
}

size_t Categories::find(const char *category) const {
    for (size_t i = 0; i < n; ++i) {
        if (strcmp(names[i].data(), category) == 0) {
            return i;
        }
    }
    return category_tiles;
}

size_t Categories::tile_of(const char *category) const {
    const size_t i = find(category);
    return i < n ? i : find("");
}

void Categories::add(const std::array<char, category_size> &category) {
    if (find(category.data()) < n) { // GUI-2 : pas tile_of(), dont le repli cachait les catégories après « Mes thèmes »
        return;
    }
    if (n < category_tiles) {
        names[n++] = category;
    } else {
        overflow = true;
    }
}

void Categories::finish() {
    if (overflow && find("") == category_tiles) {
        names[category_tiles - 1] = {};
    }
}

Error install(const char *path, uint8_t *slot_out, std::optional<uint8_t> keep) {
    const Busy busy;
    Header h;
    Error e = busy.took ? check_file(path, h) : Error::busy;
    std::optional<uint8_t> slot;
    if (e == Error::ok) {
        // Même nom et même catégorie : il remplace l'ancien (sa place comptée comme libérée) ; sinon un emplacement vide
        slot = find(id_of(h));
        if (keep && slot == keep) {
            e = Error::busy; // UI-28 : l'interface lit ce fichier (illustration ouverte) et ne le recharge qu'après l'impression
        }
    }
    if (e == Error::ok) {
        char old_path[96];
        const uint32_t replaced = slot ? (slot_path(*slot, old_path), file_size(old_path)) : 0;
        uint8_t count = 0;
        const uint32_t taken = used(&count) - replaced;
        for (uint8_t s = 0; !slot && s < slots; ++s) {
            char p[96];
            slot_path(s, p);
            if (!file_size(p)) {
                slot = s;
            }
        }
        if (!slot) {
            e = Error::full_count;
        } else if (taken + h.file_size > budget) {
            e = Error::full_space;
        } else if (free_space() < free_margin) {
            e = Error::no_space; // le fichier est déjà écrit : il reste de quoi renommer
        }
    }
    if (e == Error::ok) {
        char final_path[96];
        slot_path(*slot, final_path);
        if (::rename(path, final_path) != 0) {
            e = Error::write;
        } else if (slot_out) {
            *slot_out = *slot;
        }
    }
    if (e != Error::ok) {
        ::unlink(path);
    } else {
        ++changes;
    }
    return e;
}

Error remove(uint8_t slot) {
    const Busy busy;
    if (!busy.took) {
        return Error::busy;
    }
    char path[96];
    slot_path(slot, path);
    if (slot >= slots || !file_size(path)) {
        return Error::not_found;
    }
    if (::unlink(path) != 0) {
        return Error::write;
    }
    ++changes;
    return Error::ok;
}

bool load(uint8_t slot, th::External &theme, Sounds *sounds, std::optional<Color> *led) {
    Header h;
    if (slot >= slots || !read_slot(slot, h) || make_theme(h, theme) != Error::ok) {
        return false;
    }
    slot_path(slot, theme.path);
    theme.art = h.art.at;
    theme.boot = h.boot.at;
    theme.tile = h.tile.at;
    theme.tile_size = h.tile.size;
    if (sounds) {
        *sounds = {};
        std::array<uint8_t, 1 + cues * (1 + 4 * max_cue_notes)> buf;
        File f(theme.path.data());
        if (h.sounds.size && h.sounds.size <= buf.size() && f && f.read_at(h.sounds.at, buf.data(), h.sounds.size)) {
            if (parse_sounds(std::span<const uint8_t>(buf.data(), h.sounds.size), *sounds) != Error::ok) {
                *sounds = {};
            }
        }
    }
    if (led) {
        *led = h.led;
    }
    return true;
}

} // namespace od3d::theme_perso
