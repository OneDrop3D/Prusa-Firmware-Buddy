/// @file
/// OneDrop3D : thèmes de l'interface G, palette et illustration (theme_od3d.hpp, doc/od3d/DESIGN.md)
#include "theme_od3d.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <new>
#include <unistd.h>

#ifdef UNITTESTS
    #define malloc_fallible malloc
#else
    #include <FreeRTOS.h>
    #include <heap.h>
    #include <transfers/monitor.hpp>
#endif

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
            && a.glass.raw == b.glass.raw && a.glass_focus.raw == b.glass_focus.raw && a.warning.raw == b.warning.raw && themes[0].page_top.raw == themes[0].page_bottom.raw;
    }
    static_assert(classic_matches_style(), "Classique = la maquette G (style::classic), fond uni");

    constexpr int W = style::screen_w, H = style::screen_h;
    constexpr size_t header_size = 12; ///< "OD3A", version, bits par pixel, largeur, hauteur, couleurs
    constexpr size_t heap_reserve = 32 * 1024; ///< comme screen_files_od3d.cpp : la place du TLS de Prusa Connect
    /// Réserve des petites fenêtres (6 et 2 Ko, 09/12 : « améliore les animations ») : le tampon est rendu à la fin du
    /// dessin (release(), par Screens::Draw et Screens::Loop), il vit moins de 0,3 s. mbedTLS prend ses tampons (1 Ko,
    /// 512 o) par calloc_fallible : un tas court fait échouer une connexion, pas un écran bleu. Avec 32 Ko, il fallait
    /// 36 à 40 Ko libres sur ~61 : l'accueil se lisait ligne par ligne (~8 700 lectures au lieu de ~35)
    constexpr size_t transient_reserve = 16 * 1024;
    constexpr uint32_t max_row = W + (W + 127) / 128; ///< une ligne codée au pire (tout en indices tels quels)
    constexpr uint32_t first_window = 2048; ///< 1re lecture d'un dessin : une pastille, l'heure ne lisent pas plus

    enum Layer : int {
        canvas_layer, ///< l'illustration
        glass_layer, ///< l'illustration sous la couleur des cartes
        tabs_layer, ///< l'illustration sous la couleur de la barre d'onglets
        focus_layer, ///< l'illustration sous la couleur des cartes éclaircie : une carte de verre sous la molette
        page_layer, ///< le dégradé des pages, calculé
        layer_count,
    };

    /// Illustration ouverte : ce qui reste entre deux dessins
    struct Art {
        int fd = -1;
        uint32_t base = 0; ///< début de l'image dans le fichier (un thème personnel en contient plusieurs)
        uint32_t data_size = 0; ///< octets des lignes codées
        uint16_t colors = 0;
    };
    Art art;
    const Theme *current = &themes[0];
    std::array<uint32_t, layer_count> keys {}; ///< au format de l'écran (& 0xFCFCFC)
    bool page_on = false; ///< le fond des pages est un dégradé (thèmes illustrés ; Classique : uni)

    // Thème personnel en place : son nom et ses images ; ses couleurs, une seule fois, dans perso_theme (current pointe alors dessus)
    struct {
        std::array<char, 32> name;
        std::array<char, 96> path;
        uint32_t art, boot;
    } perso {};
    Theme perso_theme {};

    // Toujours là, sans le tas (retour du 08/12 la nuit, « le tour des blocs n'est plus transparent ») : un redessin
    // partiel fait quand le tas manquait (Prusa Connect en pleine session TLS) montrait le tour et le verre d'une carte
    // unis au milieu de l'illustration. La palette de l'image et une ligne décodée sont statiques ; sans place au tas
    // pour la fenêtre, une ligne se lit seule (deux petites lectures) : plus lent, mais les mêmes pixels.
    std::array<uint8_t, 3 * 256> rgb; ///< palette de l'illustration ouverte
    std::array<uint8_t, W> line; ///< indices de la ligne line_y
    int16_t line_y = -1;

    /// Le temps d'un dessin (pris au tas, rendu par release()) : table des lignes, puis une fenêtre de lignes codées lue
    /// d'un bloc (window(), capacity octets)
    struct Cache {
        std::array<uint32_t, H + 1> rows; ///< début de chaque ligne codée (depuis la première), puis leur taille totale
        uint32_t from = 0, to = 0; ///< octets des lignes codées présents dans window()
        uint32_t capacity = 0;
        uint8_t streak = 0; ///< lectures à la suite l'une de l'autre depuis le dernier saut (la suivante sera plus grande)

        uint8_t *window() {
            return reinterpret_cast<uint8_t *>(this + 1);
        }
    };
    Cache *cache = nullptr;
    bool no_room = false; ///< pas de place au tas pendant ce dessin : chaque ligne se lit seule jusqu'à release()

    size_t heap_free() {
#ifdef UNITTESTS
        return test_heap_free;
#else
        return xPortGetFreeHeapSize();
#endif
    }

    /// Un transfert réseau en cours (envoi de PrusaSlicer, Connect) : le tas peut s'effondrer d'un coup (écran bleu du
    /// 25/11), la réserve transitoire ne vaut plus (comme heap_allows de screen_files_od3d.cpp)
    bool transfer_running() {
#ifdef UNITTESTS
        return test_transfer;
#else
        return transfers::Monitor::instance.id().has_value();
#endif
    }

    Color mix256(Color a, Color b, int w) { // a + (b - a) × w / 256 (comme utils/od3d/themes_od3d.py)
        const auto lerp = [&](int ca, int cb) { return uint8_t(ca + ((cb - ca) * w >> 8)); };
        return Color::from_rgb(lerp(a.r, b.r), lerp(a.g, b.g), lerp(a.b, b.b));
    }

    uint32_t table_at() {
        return art.base + header_size + 3 * uint32_t(art.colors);
    }

    uint32_t data_at() {
        return table_at() + 4 * uint32_t(H + 1);
    }

    /// n octets à la suite de la dernière lecture
    bool read_on(void *to, size_t n) {
        ++reads.count;
        reads.bytes += n;
        return ::read(art.fd, to, n) == ssize_t(n);
    }

    bool read_at(uint32_t at, void *to, size_t n) {
        return ::lseek(art.fd, off_t(at), SEEK_SET) >= 0 && read_on(to, n);
    }

    void release_cache() {
        if (cache) {
            cache->~Cache();
            free(cache);
            cache = nullptr;
        }
        no_room = false;
    }

    void close_art() {
        release_cache();
        if (art.fd >= 0) {
            ::close(art.fd);
        }
        art = {};
        line_y = -1;
    }

    /// Ouvre l'image .art de path qui commence à base : en-tête, palette (statique) et taille des lignes ; false
    /// (couleurs unies) si elle manque ou est abîmée
    bool open_art(const char *path, uint32_t base) {
        close_art();
        if (!path || !path[0]) {
            return false;
        }
        art.fd = ::open(path, O_RDONLY);
        if (art.fd < 0) {
            return false;
        }
        art.base = base;
        uint8_t head[header_size];
        const uint16_t colors = read_at(base, head, sizeof head) ? uint16_t(head[10] | head[11] << 8) : 0;
        if (memcmp(head, "OD3A", 4) != 0 || head[4] != 2 || head[5] != 8 || (head[6] | head[7] << 8) != W || (head[8] | head[9] << 8) != H || colors == 0 || colors > 256) {
            close_art(); // une illustration de l'ancien format (16 couleurs) aussi : montrée unie, sans erreur
            return false;
        }
        art.colors = colors;
        uint32_t first = 1, total = 0;
        if (!read_on(rgb.data(), 3 * size_t(colors)) || !read_at(table_at(), &first, sizeof first) || !read_at(table_at() + 4 * H, &total, sizeof total)
            || first != 0 || total > H * max_row) {
            close_art();
            return false;
        }
        art.data_size = total;
        return true;
    }

    /// L'illustration du thème en place
    bool open_current_art() {
        close_art(); // GUI-1 : un thème sans image ne garde pas celle du précédent
        if (current == &perso_theme) {
            return perso.art && open_art(perso.path.data(), perso.art);
        }
        if (!current->art) {
            return false;
        }
        char path[96];
        snprintf(path, sizeof path, "%s/%s.art", art_dir, current->art);
        return open_art(path, 0);
    }

    /// Le tampon du dessin : le plus grand que le tas permet en gardant sa réserve (32 Ko pour 20 et 12 Ko, 16 Ko pour 6
    /// et 2 Ko hors d'un transfert réseau), avec la table des lignes ; false : pas de place (chaque ligne se lit alors
    /// seule, row_alone) ou table abîmée
    bool acquire() {
        if (cache) {
            return true;
        }
        if (no_room || art.fd < 0) {
            return false;
        }
        const bool transfer = transfer_running();
        for (const uint32_t window : std::array<uint32_t, 4> { 20 * 1024, 12 * 1024, 6 * 1024, first_window }) {
            const size_t bytes = sizeof(Cache) + window;
            if (heap_free() >= bytes + (window <= 6 * 1024 && !transfer ? transient_reserve : heap_reserve)) {
                if (void *block = malloc_fallible(bytes)) {
                    cache = new (block) Cache;
                    cache->capacity = window;
                    break;
                }
            }
        }
        if (!cache) {
            no_room = true;
            return false;
        }
        Cache &c = *cache;
        bool ok = read_at(table_at(), c.rows.data(), sizeof c.rows) && c.rows[0] == 0 && c.rows[H] == art.data_size;
        for (int y = 0; ok && y < H; ++y) {
            ok = c.rows[y] <= c.rows[y + 1] && c.rows[y + 1] - c.rows[y] <= max_row;
        }
        if (!ok) {
            close_art(); // table abîmée : unie jusqu'au prochain thème, sans relire à chaque dessin
            return false;
        }
        return true;
    }

    /// Fait entrer la ligne codée [start, end) dans la fenêtre. L'écran se peint de haut en bas, élément par élément :
    /// en descendant, la fenêtre s'allonge à la suite de ce qu'elle a (une lecture qui continue la précédente, de plus en
    /// plus grande) et, pleine, garde sa moitié basse, que l'élément suivant de la même rangée relira ; en remontant ou en
    /// sautant (les coins d'une carte, une pastille, l'heure), elle repart de la ligne, un peu avant, par une petite
    /// lecture. Une page entière se lit en quelques blocs.
    bool refill(Cache &c, uint32_t start, uint32_t end) {
        const uint32_t total = c.rows[H];
        static_assert(first_window >= first_window / 8 + max_row, "une ligne tient toujours dans une 1re lecture");
        if (c.from == c.to || start < c.from || start > c.to) {
            c.from = c.to = start - std::min<uint32_t>(start, first_window / 8);
            c.streak = 0;
        } else if (end - c.from > c.capacity) {
            const uint32_t keep = std::max(c.from, start - std::min(start, c.capacity / 2));
            memmove(c.window(), c.window() + (keep - c.from), c.to - keep);
            c.from = keep;
        }
        const uint32_t chunk = first_window << std::min<uint8_t>(c.streak, 3);
        const uint32_t room = c.from + c.capacity - c.to;
        const uint32_t n = std::min({ room, total - c.to, std::max(end - c.to, chunk) });
        if (!read_at(data_at() + c.to, c.window() + (c.to - c.from), n)) {
            c.from = c.to = 0;
            return false;
        }
        c.to += n;
        c.streak = uint8_t(std::min(c.streak + 1, 255));
        return true;
    }

    /// Sans fenêtre (pas de place au tas) : la ligne y lue seule, par morceaux de 64 octets décodés au fil de l'eau
    bool row_alone(int y) {
        uint32_t at[2];
        if (!read_at(table_at() + 4 * uint32_t(y), at, sizeof at) || at[0] > at[1] || at[1] - at[0] > max_row || at[1] > art.data_size
            || ::lseek(art.fd, off_t(data_at() + at[0]), SEEK_SET) < 0) {
            return false;
        }
        Unpack unpack(line.data(), W);
        uint8_t chunk[64];
        for (uint32_t left = at[1] - at[0]; left;) {
            const size_t n = std::min<uint32_t>(left, sizeof chunk);
            if (!read_on(chunk, n)) {
                return false;
            }
            unpack.feed(chunk, n);
            left -= n;
        }
        unpack.finish();
        return true;
    }

    /// La ligne y décodée dans line ; false si rien n'est lisible (la couleur nominale est alors montrée)
    bool load_row(int y) {
        if (y < 0 || y >= H || art.fd < 0) {
            return false;
        }
        if (line_y == y) {
            return true;
        }
        line_y = -1;
        if (acquire()) {
            Cache &c = *cache;
            const uint32_t start = c.rows[y], end = c.rows[y + 1];
            if ((start < c.from || end > c.to) && !refill(c, start, end)) {
                return false;
            }
            unpack_row(c.window() + (start - c.from), end - start, line.data(), W);
        } else if (art.fd < 0 || !row_alone(y)) {
            return false;
        }
        line_y = int16_t(y);
        return true;
    }

    /// Le dégradé des pages à la ligne y
    Color page(int y) {
        return mix256(current->page_top, current->page_bottom, std::clamp(y, 0, H - 1) * 256 / (H - 1));
    }

    /// Couche de la couleur clé, -1 : pas une clé
    int layer_of(uint32_t px666) {
        if (art.fd >= 0) {
            for (int l = canvas_layer; l < page_layer; ++l) {
                if (px666 == keys[l]) {
                    return l;
                }
            }
        }
        return page_on && px666 == keys[page_layer] ? page_layer : -1;
    }

    Color nominal(int layer) {
        const style::Palette &p = current->palette;
        switch (layer) {
        case canvas_layer:
            return p.canvas;
        case glass_layer:
            return p.glass;
        case focus_layer:
            return p.glass_focus;
        default:
            return p.tab_bar;
        }
    }

    /// Indice i de la palette de l'illustration vu sur la couche (comme layer_color() de utils/od3d/themes_od3d.py)
    Color art_color(int layer, uint8_t i) {
        const uint8_t *s = rgb.data() + 3 * (i < art.colors ? i : 0); // indice hors de la palette : la 1re couleur
        const Color c = Color::from_rgb(s[0], s[1], s[2]);
        const style::Palette &p = current->palette;
        switch (layer) {
        case glass_layer:
            return mix256(c, p.surface, glass_weight);
        case tabs_layer:
            return mix256(c, p.tab_bar, tabs_weight);
        case focus_layer:
            return mix256(c, style::lighter(p.surface), glass_weight);
        default:
            return c;
        }
    }

    Color pixel(int layer, int x, int y) {
        if (layer == page_layer) {
            return page(y);
        }
        if (x < 0 || x >= W || !load_row(y)) {
            return nominal(layer);
        }
        return art_color(layer, line[x]);
    }

    /// Les pixels de buffer (rect, b, g, r par pixel) d'une couleur clé deviennent ce qu'elle montre là ; les autres
    /// passent par other(px, x, y, c), qui rend vrai s'il a mis une couleur dans c
    template <class Other>
    void replace_keys(uint8_t *buffer, Rect16 rect, Other &&other) {
        const int left = rect.Left(), right = rect.Right(), bottom = rect.Bottom(); // pas à chaque point : trois appels de fonction
        for (int y = rect.Top(); y <= bottom; ++y) {
            for (int x = left; x <= right; ++x, buffer += 3) {
                const uint32_t px = (uint32_t(buffer[2]) << 16 | uint32_t(buffer[1]) << 8 | buffer[0]) & 0xFCFCFC;
                Color c;
                if (const int layer = layer_of(px); layer >= 0) {
                    c = pixel(layer, x, y);
                } else if (!other(px, x, y, c)) {
                    continue;
                }
                buffer[0] = c.b;
                buffer[1] = c.g;
                buffer[2] = c.r;
            }
        }
    }

    // ---- Vignettes (tiles.art) ----
    int tiles_fd = -1;
    std::array<uint32_t, size_t(Id::count) + 1> tile_at {}; ///< position de chaque vignette, lue à l'ouverture
    constexpr uint32_t tile_max = 32 * 1024; ///< une vignette au plus (contrôle d'un fichier abîmé)

    bool open_tiles() {
        if (tiles_fd >= 0) {
            return true;
        }
        char path[96];
        snprintf(path, sizeof path, "%s/tiles.art", art_dir);
        tiles_fd = ::open(path, O_RDONLY);
        uint8_t head[10];
        bool ok = tiles_fd >= 0 && ::read(tiles_fd, head, sizeof head) == ssize_t(sizeof head) && memcmp(head, "OD3V", 4) == 0 && head[4] == 1
            && head[5] == uint8_t(Id::count) && (head[6] | head[7] << 8) == tile_w && (head[8] | head[9] << 8) == tile_h
            && ::read(tiles_fd, tile_at.data(), sizeof tile_at) == ssize_t(sizeof tile_at);
        reads.count += 2;
        reads.bytes += sizeof head + sizeof tile_at;
        if (!ok && tiles_fd >= 0) {
            ::close(tiles_fd);
            tiles_fd = -1;
        }
        return ok;
    }

    void close_tiles() {
        if (tiles_fd >= 0) {
            ::close(tiles_fd);
            tiles_fd = -1;
        }
    }

    uint32_t u32_at(const uint8_t *p) {
        uint32_t v;
        memcpy(&v, p, sizeof v);
        return v;
    }

    // ---- Lettres posées sur une couleur clé (note_glyphs) ----
    struct Glyphs {
        bool keyed = false; ///< le tampon contient une couleur clé : patch() a du travail
        bool armed = false; ///< ... et des lettres posées sur une couleur clé
        Color bg, fg;
        uint32_t natives[16];
    };
    Glyphs glyphs;

    /// Palette en place : clés, dégradé ; l'illustration ouverte par l'appelant
    void set_current(const Theme &t) {
        release();
        current = &t;
        style::palette = t.palette;
        const style::Palette &p = t.palette;
        keys = { p.canvas.raw & 0xFCFCFC, p.glass.raw & 0xFCFCFC, p.tab_bar.raw & 0xFCFCFC, p.glass_focus.raw & 0xFCFCFC, p.screen.raw & 0xFCFCFC };
        page_on = t.page_top != t.page_bottom;
        glyphs = {};
        ++generation;
    }

} // namespace

size_t Unpack::feed(const uint8_t *in, size_t n) {
    size_t i = 0;
    for (; i < n && x < w; ++i) {
        const uint8_t c = in[i];
        if (literal) {
            out[x++] = c;
            --literal;
        } else if (repeat) {
            const size_t k = std::min<size_t>(repeat, w - x);
            memset(out + x, c, k);
            x += k;
            repeat = 0;
        } else if (c & 0x80) {
            repeat = uint16_t((c & 0x7F) + 1);
        } else {
            literal = uint16_t(c + 1);
        }
    }
    return i;
}

void Unpack::finish() {
    if (x < w) {
        memset(out + x, 0, w - x); // ligne abîmée ou trop courte : la fin à la 1re couleur
    }
    x = w;
}

size_t unpack_row(const uint8_t *in, size_t n, uint8_t *out, size_t w) {
    Unpack unpack(out, w);
    const size_t used = unpack.feed(in, n);
    unpack.finish();
    return used;
}

Tile::Tile(Id id) {
    const size_t i = size_t(id);
    if (i >= size_t(Id::count) || !open_tiles()) {
        return;
    }
    load(tiles_fd, tile_at[i], tile_at[i + 1]);
}

Tile::Tile(const char *path, uint32_t from, uint32_t size) {
    if (!size) {
        return;
    }
    const int fd = ::open(path, O_RDONLY);
    if (fd >= 0) {
        load(fd, from, from + size);
        ::close(fd);
    }
}

void Tile::load(int fd, uint32_t from, uint32_t to) {
    if (to <= from || to - from > tile_max || to - from < header_size || heap_free() < to - from + heap_reserve) {
        return; // Classique (pas de vignette), fichier abîmé, ou pas de place
    }
    size = to - from;
    block = static_cast<uint8_t *>(malloc_fallible(size));
    ++reads.count;
    reads.bytes += size;
    const uint8_t *h = block;
    colors = block && ::lseek(fd, off_t(from), SEEK_SET) >= 0 && ::read(fd, block, size) == ssize_t(size) ? uint16_t(h[10] | h[11] << 8) : 0;
    const uint32_t table = header_size + 3 * uint32_t(colors), data = table + 4 * (tile_h + 1);
    bool ok = colors && colors <= 256 && memcmp(h, "OD3A", 4) == 0 && h[4] == 2 && h[5] == 8 && (h[6] | h[7] << 8) == tile_w && (h[8] | h[9] << 8) == tile_h
        && data <= size && u32_at(block + table) == 0 && u32_at(block + table + 4 * tile_h) <= size - data; // UI-27 : sans débordement sur 32 bits
    for (int y = 0; ok && y < tile_h; ++y) {
        ok = u32_at(block + table + 4 * y) <= u32_at(block + table + 4 * (y + 1));
    }
    if (!ok) {
        free(block);
        block = nullptr;
    }
}

Tile::~Tile() {
    free(block);
}

Color Tile::at(int x, int y) {
    if (!block || x < 0 || x >= tile_w || y < 0 || y >= tile_h) {
        return current->palette.surface;
    }
    const uint32_t table = header_size + 3 * uint32_t(colors), data = table + 4 * (tile_h + 1);
    if (line_y != y) {
        const uint32_t a = u32_at(block + table + 4 * y), b = u32_at(block + table + 4 * (y + 1));
        unpack_row(block + data + a, b - a, line.data(), tile_w);
        line_y = int16_t(y);
    }
    const uint8_t *c = block + header_size + 3 * (line[x] < colors ? line[x] : 0);
    return Color::from_rgb(c[0], c[1], c[2]);
}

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
    set_current(get(id));
    open_current_art();
}

void apply(const External &theme) {
    perso.name = theme.name;
    perso.path = theme.path;
    perso.art = theme.art;
    perso.boot = theme.boot;
    perso.name.back() = perso.path.back() = '\0';
    perso_theme = Theme { perso.name.data(), false, Category::classic, nullptr, tile_w / 2, theme.palette, theme.page_top, theme.page_bottom };
    set_current(perso_theme);
    open_current_art();
}

const Theme &now() {
    return *current;
}

bool external() {
    return current == &perso_theme;
}

bool boot_art(bool on) {
    if (on && external() && perso.boot) {
        return open_art(perso.path.data(), perso.boot);
    }
    if (!on) {
        open_current_art();
    }
    return active();
}

bool active() {
    return art.fd >= 0;
}

void release() {
    close_tiles();
    release_cache();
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
    const int left = band.Left(), right = band.Right(), bottom = band.Bottom();
    for (int y = band.Top(); y <= bottom; ++y) {
        // Une couleur par ligne pour le dégradé ; une ligne décodée pour l'illustration
        const bool row = layer >= canvas_layer && layer < page_layer && load_row(y);
        const Color plain = layer == page_layer ? page(y) : layer >= 0 ? nominal(layer)
                                                                       : key;
        if (!row) {
            flat(out, right - left + 1, plain);
            out += 3 * (right - left + 1);
            continue;
        }
        int index = -1; // les voisins ont souvent la même couleur : elle n'est mélangée qu'une fois
        Color c;
        for (int x = left; x <= right; ++x) {
            if (x < 0 || x >= W) {
                c = plain;
                index = -1;
            } else if (line[x] != index) {
                index = line[x];
                c = art_color(layer, line[x]);
            }
            *out++ = c.b;
            *out++ = c.g;
            *out++ = c.r;
        }
    }
}

void finish(uint8_t *buffer, Rect16 rect) {
    if (art.fd < 0 && !page_on) {
        return;
    }
    // Presque aucun point d'une vignette n'est une couleur clé : cinq comparaisons, layer_of ne décide que s'il y en a une
    static_assert(layer_count == 5);
    const uint32_t a = keys[0], b = keys[1], c = keys[2], d = keys[3], e = keys[4];
    const int left = rect.Left(), right = rect.Right(), bottom = rect.Bottom();
    for (int y = rect.Top(); y <= bottom; ++y) {
        for (int x = left; x <= right; ++x, buffer += 3) {
            const uint32_t px = (uint32_t(buffer[2]) << 16 | uint32_t(buffer[1]) << 8 | buffer[0]) & 0xFCFCFC;
            if (px != a && px != b && px != c && px != d && px != e) {
                continue;
            }
            if (const int layer = layer_of(px); layer >= 0) {
                const Color shown = pixel(layer, x, y);
                buffer[0] = shown.b;
                buffer[1] = shown.g;
                buffer[2] = shown.r;
            }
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
    if (!glyphs.keyed) {
        return; // rien de clé dans ce tampon (Classique, textes sur les cartes) : aucun pixel n'est regardé
    }
    replace_keys(buffer, rect, [](uint32_t px, int x, int y, Color &c) {
        if (!glyphs.armed) {
            return false;
        }
        // Niveau de couverture de la lettre (1 à 14 : son bord), refait contre le vrai fond
        int level = 0;
        for (int l = 1; l < 15 && !level; ++l) {
            level = (glyphs.natives[l] & 0xFCFCFC) == px ? l : 0;
        }
        if (!level) {
            return false;
        }
        c = mix256(under(glyphs.bg, x, y), glyphs.fg, 256 * level / 15);
        return true;
    });
}

} // namespace od3d::theme
