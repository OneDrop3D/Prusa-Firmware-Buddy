// OneDrop3D : thèmes de l'interface G (theme_od3d.hpp, doc/od3d/DESIGN.md) : table, lisibilité, couleurs clés, et
// surtout le détourage : un coin, une lettre ou une icône posés sur une couleur clé se mélangent au vrai pixel de
// l'illustration, jamais à la couleur clé (le liseré du 08/12)
#include <catch2/catch_test_macros.hpp>

#include <gui/od3d/spool_draw.hpp>
#include <gui/od3d/theme_od3d.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <span>
#include <unistd.h>
#include <utility>
#include <vector>

using namespace od3d;

namespace {

double linear(int c) {
    const double v = c / 255.0;
    return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}

/// Luminance relative (WCAG) de la couleur telle que l'écran l'affiche (6 bits par canal)
double luminance(Color c) {
    return 0.2126 * linear(int(c.raw >> 16) & 0xFC) + 0.7152 * linear(int(c.raw >> 8) & 0xFC) + 0.0722 * linear(int(c.raw) & 0xFC);
}

double contrast(Color a, Color b) {
    double x = luminance(a), y = luminance(b);
    if (x < y) {
        std::swap(x, y);
    }
    return (x + 0.05) / (y + 0.05);
}

Color mix256(Color a, Color b, int w) {
    const auto lerp = [&](int ca, int cb) { return uint8_t(ca + ((cb - ca) * w >> 8)); };
    return Color::from_rgb(lerp(a.r, b.r), lerp(a.g, b.g), lerp(a.b, b.b));
}

/// Illustration d'essai : 16 couleurs bien distinctes ; à gauche un indice par pixel (codé tel quel), à droite par
/// plages de 4 pixels (codé en répétitions)
std::array<Color, 16> test_palette() {
    std::array<Color, 16> p;
    for (int i = 0; i < 16; ++i) {
        p[i] = Color::from_rgb(uint8_t(16 * i), uint8_t(255 - 12 * i), uint8_t(40 + 9 * i));
    }
    return p;
}

int test_index(int x, int y) {
    return ((x < 240 ? x : x >> 2) + 3 * y) & 15;
}

/// Codage par plages, comme packbits() de utils/od3d/themes_od3d.py
std::vector<uint8_t> pack(const std::vector<uint8_t> &row) {
    std::vector<uint8_t> out, lit;
    const auto flush = [&] {
        for (size_t i = 0; i < lit.size(); i += 128) {
            const size_t n = std::min<size_t>(128, lit.size() - i);
            out.push_back(uint8_t(n - 1));
            out.insert(out.end(), lit.begin() + i, lit.begin() + i + n);
        }
        lit.clear();
    };
    for (size_t i = 0; i < row.size();) {
        size_t j = i;
        while (j < row.size() && row[j] == row[i] && j - i < 128) {
            ++j;
        }
        if (j - i >= 2) {
            flush();
            out.push_back(uint8_t(0x80 | (j - i - 1)));
            out.push_back(row[i]);
            i = j;
        } else {
            lit.push_back(row[i++]);
        }
    }
    flush();
    return out;
}

/// Écrit <dir>/<name>.art au format 2 de utils/od3d/themes_od3d.py
void write_test_art(const std::string &dir, const char *name) {
    std::filesystem::create_directories(dir);
    FILE *f = fopen((dir + "/" + name + ".art").c_str(), "wb");
    REQUIRE(f);
    const uint8_t head[12] = { 'O', 'D', '3', 'A', 2, 8, uint8_t(style::screen_w & 255), uint8_t(style::screen_w >> 8), uint8_t(style::screen_h & 255), uint8_t(style::screen_h >> 8), 16, 0 };
    fwrite(head, 1, sizeof head, f);
    for (const Color c : test_palette()) {
        const uint8_t rgb[3] = { c.r, c.g, c.b };
        fwrite(rgb, 1, 3, f);
    }
    std::vector<uint8_t> data;
    std::vector<uint32_t> offsets;
    for (int y = 0; y < style::screen_h; ++y) {
        std::vector<uint8_t> row;
        for (int x = 0; x < style::screen_w; ++x) {
            row.push_back(uint8_t(test_index(x, y)));
        }
        offsets.push_back(uint32_t(data.size()));
        const auto packed = pack(row);
        data.insert(data.end(), packed.begin(), packed.end());
    }
    offsets.push_back(uint32_t(data.size()));
    fwrite(offsets.data(), 4, offsets.size(), f); // petit-boutiste, comme l'imprimante
    fwrite(data.data(), 1, data.size(), f);
    fclose(f);
}

/// Un dossier par processus : ctest lance les cas en parallèle, et un cas qui réécrit l'illustration pendant qu'un autre
/// la lit donnait des pixels faux (CI du 09/12)
std::string temp_dir(const char *name) {
    return (std::filesystem::temp_directory_path() / (std::string(name) + "_" + std::to_string(::getpid()))).string();
}

struct ArtFixture {
    std::string dir = temp_dir("od3d_theme_test");
    ArtFixture() {
        write_test_art(dir, "legend");
        theme::art_dir = dir.c_str();
        theme::apply(theme::Id::legend);
    }
    ~ArtFixture() {
        theme::apply(theme::Id::classic);
        theme::art_dir = "/system/res/od3d/themes";
    }
};

} // namespace

TEST_CASE("od3d theme: table, catégories, Classique = la maquette G", "[od3d][theme]") {
    CHECK(size_t(theme::Id::count) == 28); // Classique, 6 ambiances, 12 écuries, 7 pilotes, 2 équipes de France
    const theme::Theme &classic = theme::get(theme::Id::classic);
    CHECK(classic.art == nullptr);
    CHECK(classic.palette.screen == style::classic.screen);
    CHECK(classic.palette.accent == COLOR_ORANGE);
    CHECK(classic.palette.canvas == classic.palette.screen); // pas d'illustration : rien ne change
    CHECK(classic.palette.glass == classic.palette.surface);
    CHECK(classic.page_top == classic.palette.screen); // fond uni : Classique ne change pas
    CHECK(classic.page_bottom == classic.palette.screen);
    CHECK(theme::from_stored(250) == theme::Id::classic);
    CHECK(theme::get(theme::Id::count).art != nullptr); // hors bornes : le dernier, pas un débordement

    size_t total = 0;
    for (size_t c = 0; c < size_t(theme::Category::count); ++c) {
        std::array<theme::Id, size_t(theme::Id::count)> ids;
        const size_t n = theme::in_category(theme::Category(c), ids);
        CHECK(n >= 1);
        CHECK(n <= 12); // l'écran de la catégorie montre 12 tuiles au plus
        total += n;
    }
    CHECK(total == size_t(theme::Id::count));
    for (size_t i = 1; i < size_t(theme::Id::count); ++i) {
        CHECK(theme::get(theme::Id(i)).art != nullptr); // tous illustrés sauf Classique
    }
}

TEST_CASE("od3d theme: lisible, couleurs clés uniques", "[od3d][theme]") {
    const Color text_muted = style::text_muted;
    for (size_t i = 0; i < size_t(theme::Id::count); ++i) {
        const theme::Theme &t = theme::get(theme::Id(i));
        const style::Palette &p = t.palette;
        INFO(t.name);
        // Chaque texte de la v2 sur chaque fond où il se pose, comme contrast_pairs() de utils/od3d/themes_od3d.py (T109) :
        // 4,5:1 partout
        const Color grounds[] = { p.surface, p.secondary, p.choice, t.page_top, t.page_bottom, p.tab_bar, style::lighter(p.surface) };
        for (const Color ink : { style::text, style::text_soft, text_muted }) {
            for (const Color back : grounds) {
                CHECK(contrast(ink, back) >= 4.5);
            }
        }
        for (const Color back : { p.surface, p.choice, t.page_top }) {
            CHECK(contrast(p.accent, back) >= 4.5);
        }
        CHECK(contrast(p.on_accent, p.accent) >= 4.5);
        CHECK(contrast(p.on_accent, p.accent_focus) >= 4.5);
        for (const auto &[ink, fill] : { std::pair { p.warning, style::warning_fill }, std::pair { style::text_danger, style::danger_fill }, std::pair { style::ok, style::ok_fill } }) {
            CHECK(contrast(ink, p.surface) >= 4.5);
            CHECK(contrast(ink, fill) >= 4.5);
            CHECK(contrast(style::text_strong, fill) >= 4.5);
        }
        CHECK(contrast(text_muted, p.screen) >= 4.5);
        if (!t.art) {
            continue;
        }
        // Fond des pages (retour du 08/12 au soir) : un dégradé, le texte estompé et l'accent lisibles partout, des
        // cartes nettement plus claires que le haut de la page (le plus clair)
        CHECK(t.page_top != t.page_bottom);
        CHECK(contrast(text_muted, t.page_top) >= 4.5);
        CHECK(contrast(text_muted, t.page_bottom) >= 4.5);
        CHECK(contrast(p.accent, t.page_top) >= 4.5);
        CHECK(luminance(p.surface) >= 2 * luminance(t.page_top));
        CHECK(luminance(t.page_top) > luminance(t.page_bottom));
        // Les quatre clés diffèrent entre elles et de toute autre couleur de la palette ou de texte : rien d'autre ne
        // sera remplacé par l'illustration ou le dégradé
        const uint32_t keys[] = { p.canvas.raw & 0xFCFCFC, p.glass.raw & 0xFCFCFC, p.tab_bar.raw & 0xFCFCFC, p.screen.raw & 0xFCFCFC, p.glass_focus.raw & 0xFCFCFC };
        for (size_t a = 0; a < std::size(keys); ++a) {
            for (size_t b = a + 1; b < std::size(keys); ++b) {
                CHECK(keys[a] != keys[b]);
            }
        }
        for (const Color c : { p.surface, p.secondary, p.tile, p.line, p.thumb_back, p.accent, p.on_accent, p.accent_focus, p.choice, p.grid, p.crosshair, p.veil,
                 style::text, style::text_strong, style::text_muted, style::text_soft, style::text_faint, p.warning, style::danger }) {
            for (const uint32_t k : keys) {
                CHECK((c.raw & 0xFCFCFC) != k);
            }
        }
    }
}

TEST_CASE("od3d theme: illustration absente ou abîmée, couleurs unies", "[od3d][theme]") {
    const std::string dir = temp_dir("od3d_theme_absent");
    std::filesystem::remove_all(dir);
    theme::art_dir = dir.c_str();
    const uint32_t before = theme::generation;
    theme::apply(theme::Id::ferrari);
    CHECK(theme::generation == before + 1); // un écran construit avant se reconstruit
    CHECK_FALSE(theme::active());
    CHECK_FALSE(theme::is_key(style::canvas));
    CHECK(theme::under(style::canvas, 10, 10) == style::canvas);
    // Le dégradé des pages ne lit aucun fichier : il est là même sans illustration
    CHECK(theme::is_key(style::screen));
    CHECK(theme::under(style::screen, 10, 0) == theme::get(theme::Id::ferrari).page_top);

    // Ancien format (16 couleurs, version 1) : refusé, montré uni, sans lecture hors du fichier
    std::filesystem::create_directories(dir);
    FILE *f = fopen((dir + "/ferrari.art").c_str(), "wb");
    REQUIRE(f);
    const uint8_t old_head[12] = { 'O', 'D', '3', 'A', 1, 4, 0xE0, 1, 0x40, 1, 0, 0 };
    fwrite(old_head, 1, sizeof old_head, f);
    fclose(f);
    theme::apply(theme::Id::ferrari);
    CHECK_FALSE(theme::active());
    CHECK(theme::under(style::canvas, 10, 10) == style::canvas);
    theme::apply(theme::Id::classic);
    CHECK_FALSE(theme::is_key(style::screen)); // Classique : fond uni
    theme::art_dir = "/system/res/od3d/themes";
}

TEST_CASE("od3d theme: lignes codées par plages", "[od3d][theme]") {
    std::vector<uint8_t> row;
    for (int x = 0; x < style::screen_w; ++x) {
        row.push_back(uint8_t(test_index(x, 7)));
    }
    const auto packed = pack(row);
    CHECK(packed.size() < row.size()); // la moitié droite en plages
    std::array<uint8_t, style::screen_w> out;
    CHECK(theme::unpack_row(packed.data(), packed.size(), out.data(), out.size()) == packed.size());
    CHECK(std::equal(out.begin(), out.end(), row.begin()));
    // Coupée : le reste à l'indice 0, rien d'écrit au-delà de la ligne
    std::array<uint8_t, style::screen_w + 4> guard;
    guard.fill(0xAB);
    theme::unpack_row(packed.data(), packed.size() / 2, guard.data(), style::screen_w);
    CHECK(guard[style::screen_w - 1] == 0);
    CHECK(guard[style::screen_w] == 0xAB);
    // Trop longue (plage de 128 en fin de ligne) : coupée à la largeur
    const uint8_t runs[] = { 0xFF, 5, 0xFF, 5, 0xFF, 5, 0xFF, 6 };
    guard.fill(0xAB);
    theme::unpack_row(runs, sizeof runs, guard.data(), style::screen_w);
    CHECK(guard[3 * 128] == 6);
    CHECK(guard[style::screen_w - 1] == 6);
    CHECK(guard[style::screen_w] == 0xAB);
}

TEST_CASE("od3d theme: sous une couleur clé, le vrai pixel de l'illustration", "[od3d][theme]") {
    ArtFixture art;
    REQUIRE(theme::active());
    const auto pal = test_palette();
    const style::Palette &p = theme::get(theme::Id::legend).palette;
    for (const auto &[x, y] : { std::pair { 0, 0 }, { 1, 0 }, { 479, 319 }, { 200, 150 }, { 37, 211 } }) {
        const Color a = pal[test_index(x, y)];
        CHECK(theme::under(style::canvas, x, y) == a);
        CHECK(theme::under(style::glass, x, y) == mix256(a, p.surface, 150));
        CHECK(theme::under(style::tab_bar, x, y) == mix256(a, p.tab_bar, 160));
        CHECK(theme::under(style::surface, x, y) == style::surface); // pas une clé : inchangée
    }
    // Hors de l'écran : la couleur nominale, jamais une lecture hors du fichier
    CHECK(theme::under(style::canvas, -1, 5) == style::canvas);
    CHECK(theme::under(style::canvas, 5, 320) == style::canvas);
}

TEST_CASE("od3d theme: fill et patch remplacent les clés, laissent le reste", "[od3d][theme]") {
    ArtFixture art;
    const auto pal = test_palette();
    std::vector<uint8_t> buf(3 * 8 * 2);
    theme::fill(buf.data(), Rect16(100, 40, 8, 2), style::canvas);
    for (int i = 0; i < 16; ++i) {
        const int x = 100 + i % 8, y = 40 + i / 8;
        const Color c = pal[test_index(x, y)];
        CHECK((buf[3 * i] == c.b && buf[3 * i + 1] == c.g && buf[3 * i + 2] == c.r));
    }
    // Un tampon calculé : clés remplacées, autre couleur intacte
    const Color other = style::surface;
    std::array<uint8_t, 3 * 4> mixed;
    const Color in[4] = { style::canvas, other, style::glass, other };
    for (int i = 0; i < 4; ++i) {
        mixed[3 * i] = in[i].b, mixed[3 * i + 1] = in[i].g, mixed[3 * i + 2] = in[i].r;
    }
    // Rien de noté : le tampon n'est pas regardé (listes, dialogues : aucun coût par pixel)
    std::array<uint8_t, 3 * 4> untouched = mixed;
    theme::forget_glyphs();
    theme::patch(untouched.data(), Rect16(10, 20, 4, 1));
    CHECK(untouched == mixed);
    theme::note_colors(style::canvas, style::glass, other);
    theme::patch(mixed.data(), Rect16(10, 20, 4, 1));
    for (int i = 0; i < 4; ++i) {
        const Color want = in[i] == other ? other : theme::under(in[i], 10 + i, 20);
        CHECK((mixed[3 * i] == want.b && mixed[3 * i + 1] == want.g && mixed[3 * i + 2] == want.r));
    }
}

TEST_CASE("od3d theme: coin arrondi et lettre détourés contre l'illustration (contrôle du liseré)", "[od3d][theme]") {
    ArtFixture art;
    // Coin d'une carte de verre sur le fond illustré, comme display::draw_rounded_rect : chaque pixel coupé par l'arrondi
    // vaut le mélange du vrai verre et du vrai fond à ce pixel
    const int r = style::radius, x0 = 30, y0 = 60;
    int differ = 0;
    for (int cy = 0; cy < r; ++cy) {
        for (int cx = 0; cx < r; ++cx) {
            const uint8_t q = spool::corner_beyond_quarters(cx, cy, r);
            const int x = x0 + cx, y = y0 + cy;
            const Color drawn = spool::mix_quarters(theme::under(style::glass, x, y), theme::under(style::canvas, x, y), q);
            std::array<uint8_t, 3> px { drawn.b, drawn.g, drawn.r };
            theme::forget_glyphs();
            theme::patch(px.data(), Rect16(x, y, 1, 1));
            const Color shown = Color::from_rgb(px[2], px[1], px[0]);
            const Color want = q == 0 ? theme::under(style::glass, x, y) : q == 4 ? theme::under(style::canvas, x, y) : spool::mix_quarters(theme::under(style::glass, x, y), theme::under(style::canvas, x, y), q);
            CHECK((shown.raw & 0xFCFCFC) == (want.raw & 0xFCFCFC));
            // L'ancienne façon (mélange avec la couleur clé) donnait autre chose : ce test l'aurait vue
            if (q > 0 && q < 4 && (spool::mix_quarters(style::glass, style::canvas, q).raw & 0xFCFCFC) != (want.raw & 0xFCFCFC)) {
                ++differ;
            }
        }
    }
    CHECK(differ > 0);

    // Lettre blanche sur le fond illustré : niveaux de couverture natifs comme GlyphPalette (display_ex.cpp)
    uint32_t natives[16];
    for (int l = 0; l < 16; ++l) {
        const Color c = Color::from_rgb(uint8_t(style::canvas.r + (255 - style::canvas.r) * l / 15), uint8_t(style::canvas.g + (255 - style::canvas.g) * l / 15),
            uint8_t(style::canvas.b + (255 - style::canvas.b) * l / 15));
        natives[l] = c.raw & 0xFCFCFC;
    }
    theme::note_glyphs(style::canvas, COLOR_WHITE, natives);
    std::array<uint8_t, 3 * 16> glyph;
    for (int l = 0; l < 16; ++l) {
        glyph[3 * l] = uint8_t(natives[l]), glyph[3 * l + 1] = uint8_t(natives[l] >> 8), glyph[3 * l + 2] = uint8_t(natives[l] >> 16);
    }
    theme::patch(glyph.data(), Rect16(300, 100, 16, 1));
    for (int l = 0; l < 16; ++l) {
        const Color got = Color::from_rgb(glyph[3 * l + 2], glyph[3 * l + 1], glyph[3 * l]);
        const Color back = theme::under(style::canvas, 300 + l, 100);
        const Color want = l == 0 ? back : l == 15 ? Color::from_raw(natives[15]) : mix256(back, COLOR_WHITE, 256 * l / 15);
        INFO("niveau " << l);
        CHECK((got.raw & 0xFCFCFC) == (want.raw & 0xFCFCFC));
    }
    theme::forget_glyphs();
}

TEST_CASE("od3d theme: une page entière en quelques lectures, sans relire une ligne", "[od3d][theme]") {
    ArtFixture art;
    const auto pal = test_palette();
    theme::release();
    const theme::Reads before = theme::reads;
    // Comme un écran peint de haut en bas, élément par élément : chaque bande revient un peu en arrière
    std::vector<uint8_t> buf(3 * style::screen_w * 4);
    int wrong = 0;
    for (int top = 0; top < style::screen_h; top += 40) {
        for (int x0 : { 0, 160, 320 }) {
            for (int y = top; y < std::min(top + 56, int(style::screen_h)); y += 4) {
                const Rect16 band(x0, y, 160, std::min(4, style::screen_h - y));
                theme::fill(buf.data(), band, style::canvas);
                for (int i = 0; i < band.Width() * band.Height(); ++i) {
                    const Color c = pal[test_index(x0 + i % band.Width(), y + i / band.Width())];
                    wrong += !(buf[3 * i] == c.b && buf[3 * i + 1] == c.g && buf[3 * i + 2] == c.r);
                }
            }
        }
    }
    CHECK(wrong == 0);
    const uint32_t reads = theme::reads.count - before.count;
    // Avant : une lecture par ligne et par élément (plus de 1 000 ici) ; maintenant les couleurs, la table, puis une
    // fenêtre lue d'un bloc de temps en temps
    INFO(reads);
    CHECK(reads <= 100); // ~70 ici : petites lectures après chaque saut (coins), grandes en continuant
    INFO(theme::reads.bytes - before.bytes);
    CHECK(theme::reads.bytes - before.bytes < 3 * 160 * 1024); // le fichier fait ~120 Ko : lu moins de 4 fois
    theme::release();
    CHECK(theme::under(style::canvas, 479, 319) == pal[test_index(479, 319)]); // relu après release()
}

TEST_CASE("od3d theme: sans place au tas, l'illustration reste là (une ligne lue seule)", "[od3d][theme]") {
    ArtFixture art;
    const auto pal = test_palette();
    const style::Palette &p = theme::get(theme::Id::legend).palette;
    theme::release();
    theme::test_heap_free = 1024; // la réserve du TLS de Prusa Connect n'est jamais entamée
    const theme::Reads before = theme::reads;
    // Avant (08/12 la nuit) : unie, d'où le tour des cartes « plus transparent » après un redessin partiel
    CHECK(theme::under(style::canvas, 10, 10) == pal[test_index(10, 10)]);
    CHECK(theme::under(style::glass, 300, 10) == mix256(pal[test_index(300, 10)], p.surface, 150));
    CHECK(theme::under(style::screen, 10, 0) == theme::get(theme::Id::legend).page_top); // le dégradé, lui, ne lit rien
    INFO(theme::reads.count - before.count);
    CHECK(theme::reads.count - before.count <= 8); // une ligne : sa place (8 octets) puis ses octets, par 64
    theme::test_heap_free = SIZE_MAX / 2;
    CHECK(theme::under(style::canvas, 11, 11) == pal[test_index(11, 11)]);
    theme::release();
    CHECK(theme::under(style::canvas, 10, 10) == pal[test_index(10, 10)]);
    // Juste assez pour la plus petite fenêtre (2 Ko et la table des lignes, 16 Ko gardés : réserve transitoire)
    theme::release();
    theme::test_heap_free = 20 * 1024;
    CHECK(theme::under(style::canvas, 300, 200) == pal[test_index(300, 200)]);
    CHECK(theme::under(style::canvas, 3, 2) == pal[test_index(3, 2)]);
    theme::test_heap_free = SIZE_MAX / 2;
    theme::release();
}

TEST_CASE("od3d theme: dégradé des pages, une couleur par ligne", "[od3d][theme]") {
    ArtFixture art;
    const theme::Theme &t = theme::get(theme::Id::legend);
    CHECK(theme::is_key(style::screen));
    CHECK(theme::under(style::screen, 0, 0) == t.page_top);
    CHECK(theme::under(style::screen, 479, 319) == t.page_bottom);
    CHECK(theme::under(style::screen, 17, 150) == theme::under(style::screen, 400, 150));
    std::vector<uint8_t> buf(3 * 8 * 2);
    theme::fill(buf.data(), Rect16(100, 300, 8, 2), style::screen);
    const Color row0 = theme::under(style::screen, 0, 300), row1 = theme::under(style::screen, 0, 301);
    CHECK((buf[0] == row0.b && buf[1] == row0.g && buf[2] == row0.r));
    CHECK((buf[3 * 8] == row1.b && buf[3 * 8 + 1] == row1.g && buf[3 * 8 + 2] == row1.r));
    // Un texte posé sur la page : son anticrénelage se refait contre la vraie ligne
    uint32_t natives[16];
    for (int l = 0; l < 16; ++l) {
        natives[l] = (style::screen.raw & 0xFCFCFC) + uint32_t(l); // niveaux distincts, faciles à reconnaître
    }
    natives[0] = style::screen.raw & 0xFCFCFC;
    theme::note_glyphs(style::screen, COLOR_WHITE, natives);
    std::array<uint8_t, 3> px { uint8_t(natives[0]), uint8_t(natives[0] >> 8), uint8_t(natives[0] >> 16) };
    theme::patch(px.data(), Rect16(5, 10, 1, 1));
    const Color want = theme::under(style::screen, 5, 10);
    CHECK((px[0] == want.b && px[1] == want.g && px[2] == want.r));
    theme::forget_glyphs();
}

namespace {
/// Une image au format 2 (en-tête, palette de test, table, lignes) de w × h, indice test_index
std::vector<uint8_t> image_block(int w, int h) {
    std::vector<uint8_t> out = { 'O', 'D', '3', 'A', 2, 8, uint8_t(w & 255), uint8_t(w >> 8), uint8_t(h & 255), uint8_t(h >> 8), 16, 0 };
    for (const Color c : test_palette()) {
        out.insert(out.end(), { c.r, c.g, c.b });
    }
    std::vector<uint8_t> data;
    std::vector<uint32_t> offsets;
    for (int y = 0; y < h; ++y) {
        std::vector<uint8_t> row;
        for (int x = 0; x < w; ++x) {
            row.push_back(uint8_t(test_index(x, y)));
        }
        offsets.push_back(uint32_t(data.size()));
        const auto packed = pack(row);
        data.insert(data.end(), packed.begin(), packed.end());
    }
    offsets.push_back(uint32_t(data.size()));
    const auto *o = reinterpret_cast<const uint8_t *>(offsets.data());
    out.insert(out.end(), o, o + 4 * offsets.size());
    out.insert(out.end(), data.begin(), data.end());
    return out;
}
} // namespace

TEST_CASE("od3d theme: vignettes du choix du thème, un seul fichier", "[od3d][theme]") {
    ArtFixture art;
    // tiles.art : en-tête, positions, une vignette pour Légende seulement (Classique et les autres : vides)
    const auto block = image_block(theme::tile_w, theme::tile_h);
    constexpr size_t n = size_t(theme::Id::count);
    std::vector<uint32_t> at(n + 1);
    const uint32_t first = 10 + 4 * uint32_t(n + 1);
    for (size_t i = 0; i <= n; ++i) {
        at[i] = first + (i > size_t(theme::Id::legend) ? uint32_t(block.size()) : 0);
    }
    FILE *f = fopen((art.dir + "/tiles.art").c_str(), "wb");
    REQUIRE(f);
    const uint8_t head[10] = { 'O', 'D', '3', 'V', 1, uint8_t(n), uint8_t(theme::tile_w & 255), uint8_t(theme::tile_w >> 8), uint8_t(theme::tile_h), 0 };
    fwrite(head, 1, sizeof head, f);
    fwrite(at.data(), 4, at.size(), f);
    fwrite(block.data(), 1, block.size(), f);
    fclose(f);

    const auto pal = test_palette();
    {
        theme::Tile tile(theme::Id::legend);
        REQUIRE(tile.ok());
        CHECK(tile.at(0, 0) == pal[test_index(0, 0)]);
        CHECK(tile.at(219, 5) == pal[test_index(219, 5)]);
        CHECK(tile.at(3, 93) == pal[test_index(3, 93)]);
        // Lue au fil du dessin : de haut en bas, une ligne sur deux, de bas en haut, avec une voisine ouverte dans le même fichier
        theme::Tile other(theme::Id::legend);
        int wrong = 0;
        for (int pass = 0; pass < 3; ++pass) {
            for (int k = 0; k < theme::tile_h; k += pass == 1 ? 2 : 1) {
                const int y = pass == 2 ? theme::tile_h - 1 - k : k;
                for (int x = 0; x < theme::tile_w; ++x) {
                    wrong += tile.at(x, y) != pal[test_index(x, y)];
                    wrong += other.at(x, theme::tile_h - 1 - y) != pal[test_index(x, theme::tile_h - 1 - y)];
                }
            }
        }
        CHECK(wrong == 0);
        CHECK_FALSE((tile.has(-1, 0) || tile.has(theme::tile_w, 0) || tile.has(0, theme::tile_h)));
    }
    CHECK_FALSE(theme::Tile(theme::Id::classic).ok()); // pas de vignette : les couleurs du thème
    CHECK_FALSE(theme::Tile(theme::Id::ferrari).ok());
    theme::test_heap_free = 1024;
    CHECK_FALSE(theme::Tile(theme::Id::legend).ok()); // pas de place : rien n'est pris au tas
    theme::test_heap_free = SIZE_MAX / 2;
    theme::release(); // referme le fichier
    CHECK(theme::Tile(theme::Id::legend).ok());
    theme::release();
}

TEST_CASE("od3d theme: vignette d'un thème reçu, forgée : refusée sans lire hors du bloc (UI-27)", "[od3d][theme]") {
    ArtFixture art;
    const std::string path = art.dir + "/forge.t";
    const auto write = [&](const std::vector<uint8_t> &block) {
        FILE *f = fopen(path.c_str(), "wb");
        REQUIRE(f);
        fwrite(block.data(), 1, block.size(), f);
        fclose(f);
    };
    const auto good = image_block(theme::tile_w, theme::tile_h);
    write(good);
    CHECK(theme::Tile(path.c_str(), 0, uint32_t(good.size())).ok()); // la vraie est lue

    // La table des lignes : après l'en-tête et les 16 couleurs, tile_h + 1 positions u32
    const size_t table = 12 + 3 * 16, last = table + 4 * theme::tile_h;
    const auto forged = [&](size_t at, uint32_t value) {
        auto b = good;
        for (int i = 0; i < 4; ++i) {
            b[at + i] = uint8_t(value >> (8 * i));
        }
        return b;
    };
    SECTION("dernière position énorme : data + position déborde sur 32 bits et retombait sous la taille") {
        const uint32_t data = uint32_t(table + 4 * (theme::tile_h + 1));
        const auto b = forged(last, uint32_t(0) - data + 4); // data + v = 4 (mod 2^32) <= taille
        write(b);
        CHECK_FALSE(theme::Tile(path.c_str(), 0, uint32_t(b.size())).ok());
    }
    SECTION("une ligne au-delà du bloc") {
        const auto b = forged(table + 4 * 10, 0x7fffffff);
        write(b);
        CHECK_FALSE(theme::Tile(path.c_str(), 0, uint32_t(b.size())).ok());
    }
    SECTION("taille et position venues d'une autre version du fichier (remplacé entre deux lectures)") {
        CHECK_FALSE(theme::Tile(path.c_str(), 0, uint32_t(good.size()) + 4096).ok()); // le fichier est plus court
        CHECK_FALSE(theme::Tile(path.c_str(), UINT32_MAX - 8, 64).ok()); // from + size déborde
        CHECK_FALSE(theme::Tile(path.c_str(), 64, uint32_t(good.size())).ok()); // pas le début d'une image
    }
}

// ---- Redessin partiel = redessin complet (retour du 08/12 la nuit : « le tour des blocs n'est plus transparent ») ----
namespace {

/// L'écran simulé (b, g, r par pixel) et les dessins de l'afficheur, comme ili9488.cpp et display_ex.cpp : aplat d'une
/// couleur (clé : theme::fill), rectangle arrondi (corps uni, coins mélangés contre under(), puis patch) et texte (niveaux
/// de couverture natifs, puis patch)
struct Screen {
    std::vector<uint8_t> px = std::vector<uint8_t>(3 * style::screen_w * style::screen_h, 0);

    void put(Rect16 r, const std::vector<uint8_t> &buf) {
        for (int y = 0; y < r.Height(); ++y) {
            std::copy_n(buf.begin() + 3 * y * r.Width(), 3 * r.Width(), px.begin() + 3 * ((r.Top() + y) * style::screen_w + r.Left()));
        }
    }

    void fill_rect(Rect16 r, Color c) {
        std::vector<uint8_t> buf(3 * r.Width() * r.Height());
        if (theme::is_key(c)) {
            for (int y = r.Top(); y <= r.Bottom(); y += 4) { // par bandes, comme ili9488_draw_bands
                const Rect16 band(r.Left(), y, r.Width(), std::min(4, r.Bottom() + 1 - y));
                theme::fill(buf.data() + 3 * (y - r.Top()) * r.Width(), band, c);
            }
        } else {
            for (size_t i = 0; i < buf.size(); i += 3) {
                buf[i] = c.b, buf[i + 1] = c.g, buf[i + 2] = c.r;
            }
        }
        put(r, buf);
    }

    void rounded_rect(Rect16 r, Color back, Color front, int rad) {
        std::vector<uint8_t> buf(3 * r.Width() * r.Height());
        theme::note_colors(front, back, back);
        for (int y = 0; y < r.Height(); ++y) {
            for (int x = 0; x < r.Width(); ++x) {
                const int cx = x < rad ? x : r.Width() - 1 - x, cy = y < rad ? y : r.Height() - 1 - y;
                const uint8_t q = cx < rad && cy < rad ? spool::corner_beyond_quarters(cx, cy, rad) : 0;
                const int ax = r.Left() + x, ay = r.Top() + y;
                const Color c = q ? spool::mix_quarters(theme::under(front, ax, ay), theme::under(back, ax, ay), q) : front;
                uint8_t *o = buf.data() + 3 * (y * r.Width() + x);
                o[0] = c.b, o[1] = c.g, o[2] = c.r;
            }
        }
        theme::patch(buf.data(), r);
        put(r, buf);
    }

    void text(Rect16 r, Color bg, Color fg) {
        uint32_t natives[16];
        for (int l = 0; l < 16; ++l) {
            const Color c = mix256(bg, fg, 256 * l / 15);
            natives[l] = c.raw & 0xFCFCFC;
        }
        natives[0] = bg.raw & 0xFCFCFC;
        std::vector<uint8_t> buf(3 * r.Width() * r.Height());
        for (int i = 0; i < r.Width() * r.Height(); ++i) {
            const uint32_t n = natives[(i * 7 + i / r.Width()) % 16]; // des « lettres » de tous les niveaux
            buf[3 * i] = uint8_t(n), buf[3 * i + 1] = uint8_t(n >> 8), buf[3 * i + 2] = uint8_t(n >> 16);
        }
        theme::note_glyphs(bg, fg, natives);
        theme::patch(buf.data(), r);
        theme::forget_glyphs();
        put(r, buf);
    }

    /// Une carte de verre de l'accueil (Card::draw_card) : marge de 2 px au fond, corps arrondi, une ligne de texte
    void card(Rect16 outer, bool focused) {
        const Color body = focused ? style::focused(style::glass) : style::glass;
        const Rect16 in(outer.Left() + 2, outer.Top() + 2, outer.Width() - 4, outer.Height() - 4);
        fill_rect(Rect16(outer.Left(), outer.Top(), outer.Width(), 2), style::canvas);
        fill_rect(Rect16(outer.Left(), outer.Bottom() - 1, outer.Width(), 2), style::canvas);
        fill_rect(Rect16(outer.Left(), outer.Top() + 2, 2, outer.Height() - 4), style::canvas);
        fill_rect(Rect16(outer.Right() - 1, outer.Top() + 2, 2, outer.Height() - 4), style::canvas);
        rounded_rect(in, style::canvas, body, style::radius);
        text(Rect16(in.Left() + 14, in.Top() + 8, in.Width() - 28, 16), body, style::text);
    }

    /// Tout l'accueil : le fond, puis les cartes, de haut en bas
    void whole(std::span<const Rect16> cards, int focused) {
        fill_rect(style::screen_rect, style::canvas);
        for (size_t i = 0; i < cards.size(); ++i) {
            card(cards[i], int(i) == focused);
        }
    }

    /// L'accueil comme draw_whole le peint, d'une passe de haut en bas (géométrie approchée, comme la simulation du plan
    /// du 09/12) : en-tête, 6 cartes de bobines de 60 lignes côte à côte, la carte du fichier (110 lignes, deux textes,
    /// un bouton), 3 cartes de 52 lignes, puis la barre d'onglets
    void home() {
        fill_rect(Rect16(0, 0, 480, 46), style::canvas);
        text(Rect16(150, 12, 180, 16), style::canvas, style::text);
        for (int i = 0; i < 6; ++i) {
            card(Rect16(4 + 79 * i, 46, 75, 60), false);
        }
        fill_rect(Rect16(0, 106, 480, 2), style::canvas);
        card(Rect16(4, 108, 472, 110), false);
        text(Rect16(20, 140, 200, 16), style::glass, style::text);
        card(Rect16(240, 178, 228, 34), false);
        fill_rect(Rect16(0, 218, 480, 4), style::canvas);
        for (const Rect16 r : { Rect16(4, 222, 154, 52), Rect16(162, 222, 154, 52), Rect16(320, 222, 156, 52) }) {
            card(r, false);
            text(Rect16(r.Left() + 16, r.Top() + 28, r.Width() - 32, 16), style::glass, style::text);
        }
        fill_rect(Rect16(0, 274, 480, 6), style::canvas);
        for (int i = 0; i < 4; ++i) {
            fill_rect(Rect16(120 * i, 280, 120, 40), style::tab_bar);
            text(Rect16(120 * i + 20, 300, 80, 16), style::tab_bar, style::text);
        }
    }
};

} // namespace

TEST_CASE("od3d theme: un redessin partiel donne les pixels d'un redessin complet", "[od3d][theme]") {
    ArtFixture art;
    const Rect16 cards[] = { { 4, 220, 140, 52 }, { 148, 220, 188, 52 }, { 340, 220, 136, 52 }, { 8, 60, 300, 40 } };
    for (const size_t heap : { size_t(SIZE_MAX / 2), size_t(1024), size_t(20 * 1024) }) {
        INFO("tas libre pendant les redessins partiels : " << heap);
        // La référence : un écran entier, avec la place au tas, la carte 1 sous la molette
        theme::test_heap_free = SIZE_MAX / 2;
        theme::release();
        Screen whole;
        whole.whole(cards, 1);
        theme::release();
        // La même chose par morceaux, comme sur l'imprimante : accueil sans focus, puis la molette passe de la carte 0
        // à la 1 (deux cartes repeintes), puis le texte de la carte 2 change (températures), chaque fois après release()
        Screen parts;
        parts.whole(cards, -1);
        theme::release();
        theme::test_heap_free = heap;
        parts.card(cards[0], true);
        theme::release();
        parts.card(cards[0], false);
        parts.card(cards[1], true);
        theme::release();
        const Rect16 in(cards[2].Left() + 2, cards[2].Top() + 2, cards[2].Width() - 4, cards[2].Height() - 4);
        parts.text(Rect16(in.Left() + 14, in.Top() + 8, in.Width() - 28, 16), style::glass, style::text);
        theme::release();
        size_t differ = 0;
        for (size_t i = 0; i < whole.px.size(); ++i) {
            differ += whole.px[i] != parts.px[i];
        }
        CHECK(differ == 0);
    }
    theme::test_heap_free = SIZE_MAX / 2;
    theme::release();
}

TEST_CASE("od3d theme: l'accueil entier, tas serré : les mêmes pixels, lus par blocs", "[od3d][theme]") {
    ArtFixture art;
    // Retour du 09/12 (« améliore les animations ») : sous ~40 Ko libres, l'accueil se lisait ligne par ligne
    const auto draw = [](size_t heap, uint32_t &reads) {
        theme::test_heap_free = heap;
        theme::release();
        const uint32_t before = theme::reads.count;
        Screen s;
        s.home();
        reads = theme::reads.count - before;
        theme::release();
        return s.px;
    };
    uint32_t reference_reads = 0;
    const std::vector<uint8_t> reference = draw(SIZE_MAX / 2, reference_reads); // fenêtre de 20 Ko
    // 40 Ko : fenêtre de 6 Ko (comme avant) ; 24 Ko : 6 Ko et 20 Ko : 2 Ko (réserve transitoire) ; 1 Ko : ligne seule
    const size_t heaps[] = { 32 * 1024 + 8 * 1024, 24 * 1024, 20 * 1024, 1024 };
    uint32_t reads[std::size(heaps)] = {};
    for (size_t i = 0; i < std::size(heaps); ++i) {
        INFO("tas libre : " << heaps[i]);
        CHECK(draw(heaps[i], reads[i]) == reference);
    }
    INFO("lectures : " << reference_reads << ", " << reads[0] << ", " << reads[1] << ", " << reads[2] << ", " << reads[3]);
    CHECK(10 * reads[1] <= reads[3]);
    CHECK(10 * reads[2] <= reads[3]);
    // Pendant un transfert réseau, seule la réserve de 32 Ko vaut : 24 Ko libres, ligne par ligne comme la .47
    theme::test_transfer = true;
    uint32_t transfer_reads = 0;
    CHECK(draw(24 * 1024, transfer_reads) == reference);
    CHECK(transfer_reads == reads[3]);
    theme::test_transfer = false;
    theme::test_heap_free = SIZE_MAX / 2;
}

TEST_CASE("od3d theme: une carte de verre sous la molette reste de verre", "[od3d][theme]") {
    ArtFixture art;
    const auto pal = test_palette();
    const style::Palette &p = theme::get(theme::Id::legend).palette;
    CHECK(style::focused(style::glass) == style::glass_focus);
    CHECK(theme::is_key(style::glass_focus));
    for (const auto &[x, y] : { std::pair { 0, 0 }, { 233, 99 }, { 479, 319 } }) {
        CHECK(theme::under(style::glass_focus, x, y) == mix256(pal[test_index(x, y)], style::lighter(p.surface), 150));
    }
    CHECK(style::focused(style::surface) == style::lighter(style::surface)); // une carte des autres pages : comme avant
    theme::apply(theme::Id::classic);
    CHECK(style::focused(style::glass) == style::lighter(style::classic.surface)); // Classique : comme avant
    CHECK_FALSE(theme::is_key(style::glass_focus));
}

TEST_CASE("od3d theme: une image calculée ne montre jamais une couleur clé telle quelle", "[od3d][theme]") {
    ArtFixture art;
    // Coin mélangé contre style::screen sans under() (grille des fichiers) : le pixel tout dehors vaut la clé du dégradé
    std::array<uint8_t, 3 * 3> buf;
    const Color in[3] = { style::screen, style::surface, style::canvas };
    for (int i = 0; i < 3; ++i) {
        buf[3 * i] = in[i].b, buf[3 * i + 1] = in[i].g, buf[3 * i + 2] = in[i].r;
    }
    theme::finish(buf.data(), Rect16(40, 300, 3, 1));
    const Color want[3] = { theme::under(style::screen, 40, 300), style::surface, theme::under(style::canvas, 42, 300) };
    for (int i = 0; i < 3; ++i) {
        CHECK((buf[3 * i] == want[i].b && buf[3 * i + 1] == want[i].g && buf[3 * i + 2] == want[i].r));
    }
}

TEST_CASE("od3d theme: décodage au fil de morceaux = décodage d'un bloc", "[od3d][theme]") {
    for (int y = 0; y < 40; ++y) {
        std::vector<uint8_t> row;
        for (int x = 0; x < style::screen_w; ++x) {
            row.push_back(uint8_t(test_index(x, y)));
        }
        const auto packed = pack(row);
        std::array<uint8_t, style::screen_w> whole, pieces;
        theme::unpack_row(packed.data(), packed.size(), whole.data(), whole.size());
        theme::Unpack unpack(pieces.data(), pieces.size());
        for (size_t at = 0, step = 1 + y % 7; at < packed.size(); at += step) {
            unpack.feed(packed.data() + at, std::min(step, packed.size() - at));
        }
        unpack.finish();
        CHECK(whole == pieces);
    }
}
