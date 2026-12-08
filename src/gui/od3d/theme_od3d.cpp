/// @file
/// OneDrop3D : thèmes de l'interface G, palettes et fonds calculés (theme_od3d.hpp)
#include "theme_od3d.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace od3d::theme {

namespace {

    constexpr Color rgb(uint32_t v) {
        return Color::from_raw(v);
    }

    // Canaux lus et écrits par raw seulement : les palettes sont calculées à la compilation, où l'on ne lit que le membre
    // actif de l'union de Color (from_raw)
    constexpr int channel(Color c, int shift) {
        return int(c.raw >> shift) & 0xFF;
    }

    constexpr Color from_channels(int r, int g, int b) {
        return Color::from_raw(uint32_t(std::clamp(r, 0, 255)) << 16 | uint32_t(std::clamp(g, 0, 255)) << 8 | uint32_t(std::clamp(b, 0, 255)));
    }

    constexpr Color mix(Color a, Color b, int w) { // w sur 256 ; le résultat reste entre a et b : pas de bornage
        w = std::clamp(w, 0, 256);
        const auto lerp = [&](int shift) { return uint32_t(channel(a, shift) + ((channel(b, shift) - channel(a, shift)) * w >> 8)) << shift; };
        return Color::from_raw(lerp(16) | lerp(8) | lerp(0));
    }

    constexpr Color add(Color c, int dr, int dg, int db) {
        return from_channels(channel(c, 16) + dr, channel(c, 8) + dg, channel(c, 0) + db);
    }

    /// Palette d'un thème à partir de son fond, de ses cartes, de sa barre d'onglets et de son accent, avec les mêmes
    /// écarts que la maquette G entre ses couleurs (secondaire, tuile et trait un ton au-dessus de la carte…)
    constexpr style::Palette derive(Color screen, Color surface, Color tab_bar, Color accent, bool dark_on_accent) {
        const Color thumb_back = mix(screen, surface, 140);
        return {
            .screen = screen,
            .tab_bar = tab_bar,
            .surface = surface,
            .secondary = add(surface, 10, 11, 12),
            .tile = add(surface, 14, 15, 17),
            .line = add(surface, 20, 21, 23),
            .thumb_back = thumb_back,
            .accent = accent,
            .on_accent = dark_on_accent ? COLOR_BLACK : COLOR_WHITE,
            .accent_focus = mix(accent, COLOR_WHITE, 64),
            .choice = mix(screen, accent, 36),
            .grid = add(thumb_back, 10, 12, 12),
            .crosshair = mix(thumb_back, accent, 115),
            .veil = mix(COLOR_BLACK, screen, 115),
        };
    }

    // Fibre de carbone des écuries : même fond, même cartes
    constexpr Color carbon_top = rgb(0x17181B), carbon_bottom = rgb(0x0E0F11), carbon_key = rgb(0x131416);
    constexpr Color carbon_surface = rgb(0x1E1F22), carbon_tabs = rgb(0x0C0D0F);

    constexpr Theme team(const char *name, Color accent, Color ink, Color ink2, uint8_t variant) {
        return { name, false, derive(carbon_key, carbon_surface, carbon_tabs, accent, true), Motif::livery, carbon_top, carbon_bottom, ink, ink2, variant };
    }

    // Les couleurs des motifs restent sous une luminance de 0,053 : le texte le plus pâle (style::text_muted) garde un
    // contraste de 4,5:1 sur n'importe quel pixel du fond (tests/unit/feature/od3d/theme_od3d_test.cpp)
    constexpr std::array<Theme, size_t(Id::count)> themes { {
        { "Classic", true, style::classic, Motif::none, style::classic.screen, style::classic.screen, style::classic.screen, style::classic.screen },
        // Forêt profonde et or (esprit « légende »), motif original : treillis doré et lisière de sapins
        { "Legend", true, derive(rgb(0x0D2118), rgb(0x1B2A22), rgb(0x09140E), rgb(0xE9B949), true), Motif::forest, rgb(0x123222), rgb(0x061510), rgb(0x463816), rgb(0x04100A) },
        // Écuries de F1 2026 : couleurs de la livrée, sans logo ; l'accent est éclairci quand la couleur de l'écurie
        // n'atteint pas 4,5:1 sur les cartes (rouges)
        team("McLaren", rgb(0xFF8000), rgb(0x5C2E00), rgb(0x34373B), 0),
        team("Ferrari", rgb(0xFF4655), rgb(0x7A0017), rgb(0x3C3900), 1),
        team("Red Bull", rgb(0xFFC906), rgb(0x1D2A6D), rgb(0x7A0300), 0),
        team("Mercedes", rgb(0x27F4D2), rgb(0x393B3F), rgb(0x0A4238), 2),
        team("Aston Martin", rgb(0xCEDC00), rgb(0x00423D), rgb(0x393D00), 0),
        team("Alpine", rgb(0x0093CC), rgb(0x003F58), rgb(0x562D40), 1),
        team("Williams", rgb(0x64C4FF), rgb(0x003290), rgb(0x203D51), 0),
        team("Racing Bulls", rgb(0x6692FF), rgb(0x283964), rgb(0x7A0017), 1),
        team("Haas", rgb(0xFF5A66), rgb(0x393B3E), rgb(0x7A0017), 2),
        team("Audi", rgb(0xFF3D57), rgb(0x79021B), rgb(0x393B3E), 2),
        // Cadillac : livrée moitié blanche, moitié noire, d'où le fond en deux moitiés et l'accent argent
        { "Cadillac", false, derive(rgb(0x18181A), rgb(0x222225), carbon_tabs, rgb(0xE6E7EA), true), Motif::split, rgb(0x3A3A3D), rgb(0x0A0A0B), rgb(0x404043), rgb(0x0E0E10) },
        { "Northern Lights", true, derive(rgb(0x0A1626), rgb(0x18222F), rgb(0x070D16), rgb(0x3DDC97), true), Motif::aurora, rgb(0x050B1E), rgb(0x0B1E2A), rgb(0x134831), rgb(0x472F80) },
        { "Synthwave", true, derive(rgb(0x1A0A26), rgb(0x261A33), rgb(0x0F0617), rgb(0xFF4FD8), true), Motif::synthwave, rgb(0x0E0420), rgb(0x3A0F3E), rgb(0x621E53), rgb(0x563014) },
        { "Ocean depths", true, derive(rgb(0x062033), rgb(0x132A3A), rgb(0x03111C), rgb(0x2EC4D6), true), Motif::ocean, rgb(0x0A3550), rgb(0x020C16), rgb(0x10454C), rgb(0x06182A) },
        { "Starry Night", true, derive(rgb(0x0A0F26), rgb(0x181D33), rgb(0x05081A), rgb(0x8FB8FF), true), Motif::stars, rgb(0x0E1438), rgb(0x04060F), rgb(0x3E3E42), rgb(0x1E2240) },
        { "Forge embers", true, derive(rgb(0x1A0B07), rgb(0x2A1A15), rgb(0x0E0604), rgb(0xFF8A3D), true), Motif::embers, rgb(0x0C0705), rgb(0x2C0E06), rgb(0x5E2C10), rgb(0x503C17) },
    } };

    // Le fond se calcule pour chaque pixel peint, pendant l'envoi DMA du précédent (~0,6 µs par pixel à 40 MHz) : pas de
    // division par une variable ni de flottant ici, seulement des tables, des multiplications et des constantes

    /// Quart de sinusoïde × 127 sur 64 pas (approximation de Bhaskara, ±0,2 %, calculée à la compilation)
    constexpr std::array<int8_t, 65> quarter = [] {
        std::array<int8_t, 65> q {};
        for (int h = 0; h <= 64; ++h) {
            q[h] = int8_t(16 * h * (128 - h) * 127 / (5 * 128 * 128 - 4 * h * (128 - h)));
        }
        return q;
    }();

    /// sin(2π p / 256) × 127
    constexpr int sin8(int p) {
        p &= 255;
        const int i = p & 63, v = (p & 64) ? quarter[64 - i] : quarter[i];
        return p & 128 ? -v : v;
    }
    static_assert(sin8(0) == 0 && sin8(64) == 127 && sin8(192) == -127 && sin8(32) > 85 && sin8(32) < 95);

    /// Phase de x sur une période de period px (256 = un tour), sans division à l'exécution
    template <int period>
    constexpr int phase(int x) {
        constexpr int per_px = (256 << 8) / period; // Q8
        return x * per_px >> 8;
    }

    constexpr uint32_t hash(uint32_t x, uint32_t y) {
        uint32_t h = x * 0x27D4EB2Du ^ y * 0x165667B1u;
        h ^= h >> 15;
        h *= 0x85EBCA77u;
        h ^= h >> 13;
        return h;
    }

    /// Une lisière de sapins posée sur ground : le pixel est-il dans un sapin ?
    template <int period, int offset, int min_h, int range>
    constexpr bool in_tree(int x, int y, int ground) {
        const int i = (x + offset) / period;
        const uint32_t h = hash(uint32_t(i), uint32_t(period));
        const int cx = i * period - offset + period / 2 + int(h % 7) - 3;
        const int top = ground - min_h - int((h >> 8) % uint32_t(range));
        return y >= top && std::abs(x - cx) * 5 <= (y - top) * 2 + 3;
    }

    Color forest(const Theme &t, Color c, int x, int y) {
        constexpr int ground = 322; // bas de l'écran : la lisière se voit sous la barre d'onglets voilée et au-dessus
        const bool front = y >= ground - 48 && in_tree<31, 13, 18, 30>(x, y, ground); // rang de devant, plus sombre
        if (front) {
            return t.ink2;
        }
        if (y >= ground - 80 && in_tree<23, 0, 44, 36>(x, y, ground)) {
            return mix(c, t.ink2, 150);
        }
        // Treillis de losanges de 40 px, plus marqué en haut
        if ((x + y) % 40 == 0 || (x - y + 4000) % 40 == 0) {
            return mix(c, t.ink, std::clamp(200 - y * 3 / 4, 0, 200));
        }
        // Lucioles
        if (y < 230 && hash(x, y) % 2600 == 0) {
            return t.ink;
        }
        return c;
    }

    Color livery(const Theme &t, Color c, int x, int y) {
        // Sergé 2/2 : le fil du dessus éclairé de biais
        const int cell = ((x >> 2) + (y >> 2)) & 3;
        const int shade = cell < 2 ? 3 + (x & 3) : (y & 3);
        c = add(c, shade, shade, shade + 1);
        // Bandes de la livrée : d le long de la bande ; plus claire au milieu (vernis), sur ~20 px depuis les bords
        const auto band = [&](int d, int from, int width, Color ink) {
            const int in = d - from;
            if (in < 0 || in >= width) {
                return false;
            }
            c = mix(c, ink, 170 + std::min(std::min(in, width - 1 - in) * 4, 86));
            return true;
        };
        switch (t.variant) {
        case 1: { // chevron couché qui pointe vers la gauche, en bas
            const int d = x - 2 * std::abs(y - 196);
            band(d, 236, 58, t.ink) || band(d, 300, 7, t.ink2) || band(x + 2 * y, 96, 30, t.ink);
            break;
        }
        case 2: { // rayures presque horizontales en bas, une rayure fine en haut
            const int d = 8 * y - x;
            band(d, 1480, 110, t.ink) || band(d, 1610, 26, t.ink2) || band(d, 1660, 40, t.ink) || band(d, 120, 26, t.ink2);
            break;
        }
        default: { // deux bandes en biais : une large et un filet en bas à droite, un rappel en haut à gauche
            const int d = x + 2 * y;
            band(d, 760, 76, t.ink) || band(d, 844, 8, t.ink2) || band(d, 92, 36, t.ink) || band(d, 134, 4, t.ink2);
            break;
        }
        }
        return c;
    }

    Color split(const Theme &t, int x, int y) {
        // Moitié claire, moitié noire, séparées en biais et fondues sur 90 px ; chevrons de 40 px en bandes de 8
        Color c = mix(t.top, t.bottom, (x + y / 2 - 190) * 256 / 90);
        if (((y + std::abs(x % 40 - 20)) / 8) & 1) {
            c = add(c, -9, -9, -8); // plus sombre côté clair, à peine plus clair côté noir
            c = channel(c, 16) < 0x10 ? add(c, 14, 14, 15) : c;
        }
        return c;
    }

    /// Un voile d'aurore : base ondulée, il monte en s'effaçant au-dessus et s'arrête net dessous
    Color veil(const Theme &t, Color c, int x, int y, int base, int streak_phase, int strength) {
        const int above = base - y;
        if (above < -10 || above > 90) {
            return c;
        }
        const int fade = above < 0 ? 256 + above * 25 : 256 - above * 182 / 64; // ≈ 256 − above × 256 / 90
        const int streak = 150 + (sin8(x * 9 + streak_phase) * 100 >> 7); // rideaux verticaux
        const Color ink = mix(t.ink, t.ink2, std::clamp(above * 3, 0, 256));
        return mix(c, ink, (fade * streak >> 8) * strength >> 8);
    }

    Color aurora(const Theme &t, Color c, int x, int y) {
        // Étoiles pâles du ciel
        if (y < 200 && hash(x, y) % 1700 == 0) {
            c = add(c, 34, 34, 40);
        }
        // Un voile dans l'en-tête, un autre au bas de l'écran (sous la barre d'onglets voilée) : là où le fond se voit
        const int ripple = sin8(phase<113>(x) + 40) * 8 >> 7;
        c = veil(t, c, x, y, 52 + (sin8(phase<310>(x)) * 22 >> 7) + ripple, 0, 256);
        return veil(t, c, x, y, 318 + (sin8(phase<220>(x) + 70) * 16 >> 7) + ripple, 50, 200);
    }

    Color synthwave(const Theme &t, Color c, int x, int y) {
        constexpr int horizon = 200;
        if (y < horizon) {
            // Soleil rayé dans l'en-tête, entre le titre et les températures (le fond s'y voit sur toute la largeur)
            const int dx = x - 214, dy = y - 46;
            if (dx * dx + dy * dy < 44 * 44) {
                const int cut = y - 22;
                if (cut > 0 && cut % 7 < cut / 7) {
                    return c;
                }
                return mix(t.ink2, t.ink, (y + 2) * 256 / 92);
            }
            return c;
        }
        if (y == horizon) {
            return t.ink2;
        }
        // Sol : grille en perspective qui fuit vers le centre de l'horizon
        c = mix(t.bottom, rgb(0x08020F), (y - horizon) * 256 / 120);
        // Par ligne du sol : 48/profondeur en Q16 et « une ligne de la grille passe ici » (tables calculées à la compilation)
        struct Ground {
            int32_t inv; ///< (48 << 16) / profondeur
            bool row;
        };
        static constexpr auto ground = [] {
            std::array<Ground, style::screen_h - horizon> g {};
            for (int i = 0; i < int(g.size()); ++i) {
                const int depth = i + 3;
                g[i] = { (48 << 16) / depth, 2400 / depth / 24 != 2400 / (depth + 1) / 24 };
            }
            return g;
        }();
        const Ground &g = ground[std::min(y - horizon - 1, int(ground.size()) - 1)];
        const int u0 = (x - 240) * g.inv >> 16, u1 = (x + 1 - 240) * g.inv >> 16;
        const bool row = g.row, column = (u0 + 4800) / 40 != (u1 + 4800) / 40;
        return row || column ? mix(c, t.ink, 230) : c;
    }

    Color ocean(const Theme &t, Color c, int x, int y) {
        // Une vague dans l'en-tête, une au milieu, la houle sous la barre d'onglets voilée
        const int chop = phase<61>(x);
        const int crests[4] = {
            24 + (sin8(phase<150>(x)) * 11 >> 7) + (sin8(chop) * 3 >> 7),
            150 + (sin8(phase<200>(x) + 60) * 9 >> 7) + (sin8(chop + 20) * 3 >> 7),
            282 + (sin8(phase<250>(x) + 120) * 7 >> 7) + (sin8(chop + 40) * 3 >> 7),
            302 + (sin8(phase<300>(x) + 180) * 5 >> 7) + (sin8(chop + 60) * 3 >> 7),
        };
        int layers = 0;
        for (const int crest : crests) {
            if (y == crest) {
                return mix(c, t.ink, 220); // écume
            }
            layers += y > crest;
        }
        return mix(c, t.ink2, layers * 40);
    }

    Color stars(const Theme &t, Color c, int x, int y) {
        // Voie lactée en biais
        const int d = std::abs(x - 2 * y + 260);
        const uint32_t h = hash(x, y);
        const int glow = std::max(0, 120 - d);
        c = mix(c, t.ink2, glow * int(160 + (h & 95)) / 128);
        if (glow ? h % 170u == 0 : h % 700u == 0) {
            return mix(c, t.ink, 110 + int(h >> 24) % 140);
        }
        // Grosses étoiles en croix, une par case de 48 px au plus
        const int cx = x / 48, cy = y / 48;
        const uint32_t hc = hash(uint32_t(cx) + 7919u, uint32_t(cy));
        if (hc % 3 == 0) {
            const int sx = cx * 48 + int(hc >> 8) % 40 + 4, sy = cy * 48 + int(hc >> 16) % 40 + 4;
            const int m = std::abs(x - sx) + std::abs(y - sy);
            if (m == 0) {
                return t.ink;
            }
            if (m == 1 && (x == sx || y == sy)) {
                return mix(c, t.ink, 150);
            }
        }
        return c;
    }

    Color embers(const Theme &t, Color c, int x, int y) {
        // Lueur du foyer en bas, ondulée par la chaleur
        const int rise = y - 150 + sin8(x * 2 + sin8(y * 3) / 4) * 6 / 127;
        if (rise > 0) {
            c = mix(c, t.ink, std::min(rise * 3 / 2, 190));
        }
        // Braises qui montent : une par case de 36 px au plus, en croix, plus vives près du foyer
        const int cx = x / 36, cy = y / 36;
        const uint32_t hc = hash(uint32_t(cx) + 104729u, uint32_t(cy));
        if (hc % 4 < 2) {
            const int sx = cx * 36 + int(hc >> 8) % 30 + 3, sy = cy * 36 + int(hc >> 16) % 30 + 3;
            const int m = std::abs(x - sx) + std::abs(y - sy);
            if (m <= 1) {
                return mix(m ? c : t.ink, t.ink2, m ? 150 : std::clamp(y - 40, 60, 256));
            }
        }
        return c;
    }

    constexpr uint8_t bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

} // namespace

const Theme &get(Id id) {
    return themes[std::min(size_t(id), themes.size() - 1)];
}

Id from_stored(uint8_t value) {
    return value < uint8_t(Id::count) ? Id(value) : Id::classic;
}

void apply(Id id) {
    const Theme &t = get(id);
    style::palette = t.palette;
    key666 = t.palette.screen.raw & 0xFCFCFC;
    tab666 = t.palette.tab_bar.raw & 0xFCFCFC;
    active = t.motif == Motif::none ? nullptr : &t;
}

namespace {
    /// Le dégradé de la ligne y (calculé une fois par ligne dans fill())
    Color row_base(const Theme &t, int y) {
        return mix(t.top, t.bottom, y * 256 / style::screen_h);
    }

    Color shade(const Theme &t, Color c, int x, int y) {
        switch (t.motif) {
        case Motif::none:
            return t.palette.screen;
        case Motif::forest:
            c = forest(t, c, x, y);
            break;
        case Motif::livery:
            c = livery(t, c, x, y);
            break;
        case Motif::split:
            c = split(t, x, y);
            break;
        case Motif::aurora:
            c = aurora(t, c, x, y);
            break;
        case Motif::synthwave:
            c = synthwave(t, c, x, y);
            break;
        case Motif::ocean:
            c = ocean(t, c, x, y);
            break;
        case Motif::stars:
            c = stars(t, c, x, y);
            break;
        case Motif::embers:
            c = embers(t, c, x, y);
            break;
        }
        // Trame 4 × 4 : l'écran ne garde que 6 bits par couleur, les dégradés en marches se voyaient. Les fonds restent
        // sombres (luminance ≤ 0,053, testée) : + 3 ne déborde d'aucun canal
        return Color::from_raw(c.raw + (bayer[(y & 3) * 4 + (x & 3)] >> 2) * 0x010101u);
    }
} // namespace

Color backdrop(const Theme &t, int x, int y) {
    return shade(t, row_base(t, y), x, y);
}

Color tab_glass(const Theme &t, int x, int y) {
    return mix(backdrop(t, x, y), t.palette.tab_bar, 150);
}

void fill(const Theme &t, uint8_t *out, Rect16 band, bool tabs) {
    for (int y = band.Top(); y <= band.Bottom(); ++y) {
        const Color base = row_base(t, y);
        for (int x = band.Left(); x <= band.Right(); ++x) {
            const Color c = tabs ? mix(shade(t, base, x, y), t.palette.tab_bar, 150) : shade(t, base, x, y);
            *out++ = c.b;
            *out++ = c.g;
            *out++ = c.r;
        }
    }
}

void patch(const Theme &t, uint8_t *buffer, Rect16 rect) {
    for (int y = rect.Top(); y <= rect.Bottom(); ++y) {
        for (int x = rect.Left(); x <= rect.Right(); ++x, buffer += 3) {
            const uint32_t px = (uint32_t(buffer[2]) << 16 | uint32_t(buffer[1]) << 8 | buffer[0]) & 0xFCFCFC;
            if (px == key666 || px == tab666) {
                const Color c = px == key666 ? backdrop(t, x, y) : tab_glass(t, x, y);
                buffer[0] = c.b;
                buffer[1] = c.g;
                buffer[2] = c.r;
            }
        }
    }
}

} // namespace od3d::theme
