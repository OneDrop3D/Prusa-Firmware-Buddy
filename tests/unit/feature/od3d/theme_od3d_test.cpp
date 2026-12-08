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

/// Illustration d'essai : 16 couleurs bien distinctes, indice (x + 3y) & 15
std::array<Color, 16> test_palette() {
    std::array<Color, 16> p;
    for (int i = 0; i < 16; ++i) {
        p[i] = Color::from_rgb(uint8_t(16 * i), uint8_t(255 - 12 * i), uint8_t(40 + 9 * i));
    }
    return p;
}

int test_index(int x, int y) {
    return (x + 3 * y) & 15;
}

/// Écrit <dir>/<name>.art au format de utils/od3d/themes_od3d.py
void write_test_art(const std::string &dir, const char *name) {
    std::filesystem::create_directories(dir);
    FILE *f = fopen((dir + "/" + name + ".art").c_str(), "wb");
    REQUIRE(f);
    const uint8_t head[12] = { 'O', 'D', '3', 'A', 1, 4, uint8_t(style::screen_w & 255), uint8_t(style::screen_w >> 8), uint8_t(style::screen_h & 255), uint8_t(style::screen_h >> 8), 0, 0 };
    fwrite(head, 1, sizeof head, f);
    for (const Color c : test_palette()) {
        const uint8_t rgb[3] = { c.r, c.g, c.b };
        fwrite(rgb, 1, 3, f);
    }
    for (int y = 0; y < style::screen_h; ++y) {
        for (int x = 0; x < style::screen_w; x += 2) {
            const uint8_t b = uint8_t(test_index(x, y) << 4 | test_index(x + 1, y));
            fwrite(&b, 1, 1, f);
        }
    }
    fclose(f);
}

struct ArtFixture {
    std::string dir = (std::filesystem::temp_directory_path() / "od3d_theme_test").string();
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
        CHECK(contrast(p.on_accent, p.accent) >= 4.5);
        CHECK(contrast(p.accent, p.surface) >= 4.5);
        CHECK(contrast(text_muted, p.surface) >= 4.5);
        CHECK(contrast(text_muted, p.screen) >= 4.5);
        if (!t.art) {
            continue;
        }
        // Les trois clés diffèrent entre elles et de toute autre couleur de la palette ou de texte : rien d'autre ne
        // sera remplacé par l'illustration
        const uint32_t keys[] = { p.canvas.raw & 0xFCFCFC, p.glass.raw & 0xFCFCFC, p.tab_bar.raw & 0xFCFCFC };
        CHECK(keys[0] != keys[1]);
        CHECK(keys[0] != keys[2]);
        CHECK(keys[1] != keys[2]);
        for (const Color c : { p.screen, p.surface, p.secondary, p.tile, p.line, p.thumb_back, p.accent, p.on_accent, p.accent_focus, p.choice, p.grid, p.crosshair, p.veil,
                 style::text, style::text_strong, style::text_muted, style::text_soft, style::text_faint, style::warning, style::danger }) {
            for (const uint32_t k : keys) {
                CHECK((c.raw & 0xFCFCFC) != k);
            }
        }
    }
}

TEST_CASE("od3d theme: illustration absente ou abîmée, couleurs unies", "[od3d][theme]") {
    const std::string dir = (std::filesystem::temp_directory_path() / "od3d_theme_absent").string();
    std::filesystem::remove_all(dir);
    theme::art_dir = dir.c_str();
    const uint32_t before = theme::generation;
    theme::apply(theme::Id::ferrari);
    CHECK(theme::generation == before + 1); // un écran construit avant se reconstruit
    CHECK_FALSE(theme::active());
    CHECK_FALSE(theme::is_key(style::canvas));
    CHECK(theme::under(style::canvas, 10, 10) == style::canvas);
    theme::apply(theme::Id::classic);
    theme::art_dir = "/system/res/od3d/themes";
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
