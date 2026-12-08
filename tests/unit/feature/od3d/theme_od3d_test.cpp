// OneDrop3D : thèmes de l'interface G (theme_od3d.hpp) : lisibilité de chaque thème sur tout son fond, Classique
// identique à la maquette G, choix enregistré, remplacement de la couleur du fond dans les tampons de l'écran
#include <catch2/catch_test_macros.hpp>

#include <gui/od3d/theme_od3d.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdio>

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

/// Écrit les fonds en PPM pour l'aperçu (~/Desktop/Prusa Firmware/maquettes/themes.html), seulement si demandé
void write_ppm(const char *dir, int index, const theme::Theme &t) {
    char path[512];
    snprintf(path, sizeof path, "%s/theme_%02d.ppm", dir, index);
    if (FILE *f = fopen(path, "wb")) {
        fprintf(f, "P6 %d %d 255\n", style::screen_w, style::screen_h);
        for (int y = 0; y < style::screen_h; ++y) {
            for (int x = 0; x < style::screen_w; ++x) {
                const Color c = theme::backdrop(t, x, y);
                const uint8_t px[3] = { uint8_t(c.r & 0xFC), uint8_t(c.g & 0xFC), uint8_t(c.b & 0xFC) };
                fwrite(px, 1, 3, f);
            }
        }
        fclose(f);
    }
}

} // namespace

TEST_CASE("od3d theme: Classique, l'écurie de F1 et les autres, une place enregistrée chacun", "[od3d][theme]") {
    CHECK(size_t(theme::Id::count) == 18); // Classique, Légende, 11 écuries, 5 autres
    const theme::Theme &classic = theme::get(theme::Id::classic);
    CHECK(classic.motif == theme::Motif::none);
    CHECK(classic.palette.screen == Color::from_raw(0x1B1C1E));
    CHECK(classic.palette.accent == COLOR_ORANGE);
    CHECK(classic.palette.accent_focus == Color::from_raw(0xFA8B54));
    CHECK(theme::from_stored(0) == theme::Id::classic);
    CHECK(theme::from_stored(uint8_t(theme::Id::forge)) == theme::Id::forge);
    CHECK(theme::from_stored(uint8_t(theme::Id::count)) == theme::Id::classic);
    CHECK(theme::from_stored(255) == theme::Id::classic);
}

TEST_CASE("od3d theme: textes lisibles sur chaque pixel du fond et sur les cartes", "[od3d][theme]") {
    const char *dir = std::getenv("OD3D_THEMES_PPM");
    for (int i = 0; i < int(theme::Id::count); ++i) {
        const theme::Theme &t = theme::get(theme::Id(i));
        const style::Palette &p = t.palette;
        INFO(t.name);
        if (dir) {
            write_ppm(dir, i, t);
        }
        // La couleur que le motif remplace : ni le noir ni le blanc des écrans de Prusa, ni une couleur de nos cartes
        const uint32_t key = p.screen.raw & 0xFCFCFC;
        CHECK(key != 0);
        CHECK(key != 0xFCFCFC);
        const uint32_t tabs = p.tab_bar.raw & 0xFCFCFC;
        for (const Color other : { p.surface, p.secondary, p.tile, p.line, p.thumb_back, p.veil, p.choice, p.accent, p.grid }) {
            CHECK((other.raw & 0xFCFCFC) != key);
            CHECK((other.raw & 0xFCFCFC) != tabs);
        }
        for (const Color text : { style::text_strong, style::text, style::text_soft, style::text_muted }) {
            CHECK(contrast(text, p.surface) >= 4.5);
            CHECK(contrast(text, p.screen) >= 4.5);
            CHECK(contrast(text, p.tab_bar) >= 4.5);
        }
        // L'accent sert aussi de texte (onglet actif, valeurs) : 4,5:1 sur les fonds unis, 3:1 sur le motif
        CHECK(contrast(p.accent, p.surface) >= 4.5);
        CHECK(contrast(p.accent, p.tab_bar) >= 4.5);
        CHECK(contrast(p.accent, p.screen) >= 4.5);
        CHECK(contrast(p.on_accent, p.accent) >= 4.5);
        CHECK(tabs != key);
        double worst_text = 99, worst_accent = 99;
        for (int y = 0; y < style::screen_h; ++y) {
            for (int x = 0; x < style::screen_w; ++x) {
                for (const Color c : { theme::backdrop(t, x, y), theme::tab_glass(t, x, y) }) {
                    worst_text = std::min(worst_text, contrast(style::text_muted, c));
                    worst_accent = std::min(worst_accent, contrast(p.accent, c));
                }
            }
        }
        CHECK(worst_text >= 4.5);
        CHECK(worst_accent >= 3.0);
    }
}

TEST_CASE("od3d theme: apply() met la palette et le fond du pilote en place", "[od3d][theme]") {
    theme::apply(theme::Id::legend);
    CHECK(style::screen == theme::get(theme::Id::legend).palette.screen);
    CHECK(style::accent == theme::get(theme::Id::legend).palette.accent);
    CHECK(theme::active == &theme::get(theme::Id::legend));
    CHECK(theme::key666 == (style::screen.raw & 0xFCFCFC));
    CHECK(theme::tab666 == (style::tab_bar.raw & 0xFCFCFC));
    theme::apply(theme::Id::classic);
    CHECK(style::screen == Color::from_raw(0x1B1C1E));
    CHECK(theme::active == nullptr); // Classique : le pilote ne change rien
}

TEST_CASE("od3d theme: patch ne remplace que la couleur du fond et celle de la barre d'onglets", "[od3d][theme]") {
    theme::apply(theme::Id::ocean);
    const theme::Theme &t = theme::get(theme::Id::ocean);
    const Color key = t.palette.screen, tabs = t.palette.tab_bar, other = Color::from_raw(0xF2F2F2);
    const Rect16 rect(100, 50, 4, 3);
    std::array<uint8_t, 4 * 3 * 3> buffer;
    for (size_t i = 0; i < 12; ++i) {
        const Color c = i % 2 ? other : Color::from_raw((i < 8 ? key : tabs).raw | 0x030303); // les 2 bits bas ne comptent pas
        buffer[3 * i] = c.raw & 0xFF;
        buffer[3 * i + 1] = (c.raw >> 8) & 0xFF;
        buffer[3 * i + 2] = (c.raw >> 16) & 0xFF;
    }
    theme::patch(t, buffer.data(), rect);
    for (size_t i = 0; i < 12; ++i) {
        const int x = rect.Left() + int(i % 4), y = rect.Top() + int(i / 4);
        const Color want = i % 2 ? other : i < 8 ? theme::backdrop(t, x, y) : theme::tab_glass(t, x, y);
        CHECK(buffer[3 * i] == (want.raw & 0xFF));
        CHECK(buffer[3 * i + 1] == ((want.raw >> 8) & 0xFF));
        CHECK(buffer[3 * i + 2] == ((want.raw >> 16) & 0xFF));
    }
    theme::apply(theme::Id::classic);
}
