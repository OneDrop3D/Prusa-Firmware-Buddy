/// @file
/// OneDrop3D : thèmes de l'interface G, palette et illustration (theme_od3d.hpp, doc/od3d/DESIGN.md)
#include "theme_od3d.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

#ifndef N_
    #define N_(x) x
#endif

namespace od3d::theme {

namespace {

#define OD3D_THEME_TABLE
#include "theme_table_od3d.inc"
#undef OD3D_THEME_TABLE

    constexpr bool classic_matches_style() {
        const style::Palette &a = themes[0].palette, &b = style::classic;
        return a.screen.raw == b.screen.raw && a.surface.raw == b.surface.raw && a.accent.raw == b.accent.raw && a.tab_bar.raw == b.tab_bar.raw && a.canvas.raw == b.canvas.raw
            && a.glass.raw == b.glass.raw;
    }
    static_assert(classic_matches_style(), "Classique = la maquette G (style::classic)");

    // ---- Illustration : en-tête, 16 couleurs, puis les lignes (deux pixels par octet, celui de gauche en haut) ----
    constexpr size_t header_size = 12 + 48;
    constexpr size_t row_bytes = style::screen_w / 2;

    struct Art {
        int fd = -1;
        int16_t row_y = -1; ///< ligne en mémoire (-1 : aucune)
        std::array<uint8_t, row_bytes> row;
        /// Couleurs par couche : 0 l'illustration (canvas), 1 le verre (glass), 2 la barre d'onglets
        std::array<std::array<Color, 16>, 3> lut;
        std::array<uint32_t, 3> keys {}; ///< canvas, glass, tab_bar au format de l'écran (& 0xFCFCFC)
    };
    Art art;
    const Theme *current = &themes[0];

    Color mix256(Color a, Color b, int w) { // a + (b - a) × w / 256 (comme utils/od3d/themes_od3d.py)
        const auto lerp = [&](int ca, int cb) { return uint8_t(ca + ((cb - ca) * w >> 8)); };
        return Color::from_rgb(lerp(a.r, b.r), lerp(a.g, b.g), lerp(a.b, b.b));
    }

    void close_art() {
        if (art.fd >= 0) {
            ::close(art.fd);
        }
        art.fd = -1;
        art.row_y = -1;
    }

    /// Ouvre l'illustration du thème et prépare ses couleurs ; false (rien à l'écran) si elle manque ou est abîmée
    bool open_art(const Theme &t) {
        close_art();
        if (!t.art) {
            return false;
        }
        char path[96];
        snprintf(path, sizeof path, "%s/%s.art", art_dir, t.art);
        art.fd = ::open(path, O_RDONLY);
        if (art.fd < 0) {
            return false;
        }
        uint8_t head[header_size];
        const bool ok = ::read(art.fd, head, sizeof head) == ssize_t(sizeof head) && memcmp(head, "OD3A", 4) == 0 && head[4] == 1 && head[5] == 4
            && (head[6] | head[7] << 8) == style::screen_w && (head[8] | head[9] << 8) == style::screen_h;
        if (!ok) {
            close_art();
            return false;
        }
        for (size_t i = 0; i < 16; ++i) {
            const Color c = Color::from_rgb(head[12 + 3 * i], head[13 + 3 * i], head[14 + 3 * i]);
            art.lut[0][i] = c;
            art.lut[1][i] = mix256(c, t.palette.surface, glass_weight);
            art.lut[2][i] = mix256(c, t.palette.tab_bar, tabs_weight);
        }
        art.keys = { t.palette.canvas.raw & 0xFCFCFC, t.palette.glass.raw & 0xFCFCFC, t.palette.tab_bar.raw & 0xFCFCFC };
        return true;
    }

    /// Couche de la couleur clé (0, 1, 2), -1 : pas une clé
    int layer_of(uint32_t px666) {
        if (art.fd < 0) {
            return -1;
        }
        return px666 == art.keys[0] ? 0 : px666 == art.keys[1] ? 1
            : px666 == art.keys[2]                             ? 2
                                                               : -1;
    }

    /// La ligne y en mémoire ; false si la lecture échoue (la couleur nominale est alors montrée)
    bool load_row(int y) {
        if (art.row_y == y) {
            return true;
        }
        if (y < 0 || y >= style::screen_h || ::lseek(art.fd, off_t(header_size + size_t(y) * row_bytes), SEEK_SET) < 0
            || ::read(art.fd, art.row.data(), row_bytes) != ssize_t(row_bytes)) {
            art.row_y = -1;
            return false;
        }
        art.row_y = int16_t(y);
        return true;
    }

    Color nominal(int layer) {
        const style::Palette &p = current->palette;
        return layer == 0 ? p.canvas : layer == 1 ? p.glass
                                                  : p.tab_bar;
    }

    Color pixel(int layer, int x, int y) {
        if (x < 0 || x >= style::screen_w || !load_row(y)) {
            return nominal(layer);
        }
        const uint8_t b = art.row[x >> 1];
        return art.lut[layer][(x & 1) ? (b & 0x0F) : (b >> 4)];
    }

    // ---- Lettres posées sur une couleur clé (note_glyphs) ----
    struct Glyphs {
        bool keyed = false; ///< le tampon contient une couleur clé : patch() a du travail
        bool armed = false; ///< ... et des lettres posées sur une couleur clé
        Color bg, fg;
        uint32_t natives[16];
    };
    Glyphs glyphs;

} // namespace

const Theme &get(Id id) {
    return themes[std::min(size_t(id), themes.size() - 1)];
}

Id from_stored(uint8_t value) {
    return value < uint8_t(Id::count) ? Id(value) : Id::classic;
}

size_t in_category(Category category, std::array<Id, size_t(Id::count)> &out) {
    size_t n = 0;
    for (size_t i = 0; i < themes.size(); ++i) {
        if (themes[i].category == category) {
            out[n++] = Id(i);
        }
    }
    return n;
}

void apply(Id id) {
    current = &get(id);
    style::palette = current->palette;
    open_art(*current);
    glyphs = {};
    ++generation;
}

bool active() {
    return art.fd >= 0;
}

bool is_key(Color back) {
    return layer_of(back.raw & 0xFCFCFC) >= 0;
}

Color under(Color back, int x, int y) {
    const int layer = layer_of(back.raw & 0xFCFCFC);
    return layer < 0 ? back : pixel(layer, x, y);
}

void fill(uint8_t *out, Rect16 band, Color key) {
    const int layer = layer_of(key.raw & 0xFCFCFC);
    for (int y = band.Top(); y <= band.Bottom(); ++y) {
        const bool row = layer >= 0 && load_row(y);
        const Color flat = layer >= 0 ? nominal(layer) : key;
        for (int x = band.Left(); x <= band.Right(); ++x) {
            Color c = flat;
            if (row && x >= 0 && x < style::screen_w) {
                const uint8_t b = art.row[x >> 1];
                c = art.lut[layer][(x & 1) ? (b & 0x0F) : (b >> 4)];
            }
            *out++ = c.b;
            *out++ = c.g;
            *out++ = c.r;
        }
    }
}

void note_glyphs(Color bg, Color fg, const uint32_t (&natives)[16]) {
    glyphs.armed = is_key(bg);
    glyphs.keyed = glyphs.armed || is_key(fg);
    if (glyphs.armed) {
        glyphs.bg = bg;
        glyphs.fg = fg;
        memcpy(glyphs.natives, natives, sizeof natives);
    }
}

void note_colors(Color a, Color b, Color c) {
    glyphs.keyed = is_key(a) || is_key(b) || is_key(c);
    glyphs.armed = false;
}

void forget_glyphs() {
    glyphs.armed = false;
    glyphs.keyed = false;
}

void patch(uint8_t *buffer, Rect16 rect) {
    if (art.fd < 0 || !glyphs.keyed) {
        return; // rien de clé dans ce tampon (listes, dialogues, Classique) : aucun pixel n'est regardé
    }
    for (int y = rect.Top(); y <= rect.Bottom(); ++y) {
        for (int x = rect.Left(); x <= rect.Right(); ++x, buffer += 3) {
            const uint32_t px = (uint32_t(buffer[2]) << 16 | uint32_t(buffer[1]) << 8 | buffer[0]) & 0xFCFCFC;
            Color c;
            if (const int layer = layer_of(px); layer >= 0) {
                c = pixel(layer, x, y);
            } else if (glyphs.armed) {
                // Niveau de couverture de la lettre (1 à 14 : son bord), refait contre le vrai fond
                int level = 0;
                for (int l = 1; l < 15 && !level; ++l) {
                    level = (glyphs.natives[l] & 0xFCFCFC) == px ? l : 0;
                }
                if (!level) {
                    continue;
                }
                c = mix256(under(glyphs.bg, x, y), glyphs.fg, 256 * level / 15);
            } else {
                continue;
            }
            buffer[0] = c.b;
            buffer[1] = c.g;
            buffer[2] = c.r;
        }
    }
}

} // namespace od3d::theme
