/// @file
/// OneDrop3D (25/12) : empreinte de ce que montre l'écran, pour ne renvoyer que ce qui change. L'imprimante n'a pas de copie
/// de l'écran en mémoire, et l'envoyer en entier prend 88 ms : une empreinte de 32 bits par carreau de 120 × 2 points
/// (2,6 Ko) dit si les points qui vont partir y sont déjà. Un carreau périmé à l'écran est le pire défaut possible : tout ce
/// qui ouvre une fenêtre de l'écran sans passer par note() oublie les carreaux qu'elle touche (ili9488_cmd_raset).
///
/// La forme suit l'envoi par bandes (ili9488_draw_bands) : le tampon ne tient que deux lignes de l'écran. Les paires de lignes
/// sont 0, 1-2, 3-4… 319 : le haut de la page (41) et celui des onglets (275) tombent entre deux carreaux.
/// Code pur, testé avec le vrai pilote par tests/unit/feature/od3d/banc/carreaux_test.cpp.
#pragma once

#include <algorithm>
#include <cstdint>
#include <Rect16.h>

namespace od3d {

class ScreenTiles {
public:
    static constexpr int screen_w = 480, screen_h = 320;
    static constexpr int tile_w = 120, cols = screen_w / tile_w, rows = screen_h / 2 + 1;

    /// Colonnes de l'écran, comprises ; vide : rien à envoyer
    struct Span {
        int left, right;
        bool empty() const { return left > right; }
    };

    /// Fin (exclue) d'une bande qui commence en y et peut aller jusqu'à end : au bord d'une paire de lignes
    static constexpr int aligned_end(int y, int end) {
        return end - y > 1 && end % 2 == 0 ? end - 1 : end;
    }

    /// On ne sait plus ce que montrent les carreaux que touche ce rectangle (bords compris)
    void forget(int left, int top, int right, int bottom) {
        right = std::min(right, screen_w - 1);
        bottom = std::min(bottom, screen_h - 1);
        for (int r = row_of(std::max(top, 0)); r <= row_of(bottom); ++r) {
            for (int c = std::max(left, 0) / tile_w; c <= right / tile_w; ++c) {
                known[r][c] = 0;
            }
        }
    }

    /// px : les points de band (3 octets chacun, ligne après ligne), qui vont partir. Rend les colonnes à envoyer, de la
    /// première à la dernière qui change, et retient l'écran comme si elles étaient parties : un envoi refusé doit être suivi
    /// de forget(). Une bande qui ne couvre qu'une part d'un carreau retient cette part (ses bords comptent dans l'empreinte)
    Span note(const uint8_t *px, Rect16 band) {
        const int left = band.Left(), right = band.Right(), top = band.Top(), bottom = band.Bottom(), stride = 3 * band.Width();
        Span s { screen_w, -1 };
        for (int r = row_of(top); r <= row_of(bottom); ++r) {
            const int y0 = std::max(top, 2 * r - 1), y1 = std::min(bottom, 2 * r);
            for (int c = left / tile_w; c <= right / tile_w; ++c) {
                const int x0 = std::max(left, c * tile_w), x1 = std::min(right, c * tile_w + tile_w - 1);
                uint32_t h = seed(x0, x1, y0, y1);
                for (int y = y0; y <= y1; ++y) {
                    h = hash(h, px + (y - top) * stride + 3 * (x0 - left), 3 * (x1 - x0 + 1));
                }
                h = h ? h : 1; // 0 : inconnu
                if (known[r][c] != h) {
                    known[r][c] = h;
                    s.left = std::min(s.left, x0);
                    s.right = std::max(s.right, x1);
                }
            }
        }
        return s;
    }

private:
    static constexpr int row_of(int y) { return (y + 1) / 2; }

    [[gnu::always_inline]] static uint32_t mix(uint32_t h, uint32_t w) { // -Os en ferait un appel par mot : 18 ms par écran au lieu de 4
        return ((h << 5 | h >> 27) ^ w) * 0x9E3779B1u;
    }

    static uint32_t seed(int x0, int x1, int y0, int y1) {
        return mix(uint32_t(x0) << 16 | uint32_t(x1), uint32_t(y0) << 16 | uint32_t(y1));
    }

    /// n octets (un multiple de 3), quatre à la fois, déroulé : 115 000 mots pour un écran
    static uint32_t hash(uint32_t h, const uint8_t *p, int n) {
        using Word [[gnu::may_alias, gnu::aligned(1)]] = uint32_t;
        for (; n >= 24; n -= 24, p += 24) {
            const Word *const w = reinterpret_cast<const Word *>(p);
            h = mix(h, w[0]);
            h = mix(h, w[1]);
            h = mix(h, w[2]);
            h = mix(h, w[3]);
            h = mix(h, w[4]);
            h = mix(h, w[5]);
        }
        for (; n > 0; n -= 3, p += 3) {
            h = mix(h, uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16);
        }
        return h;
    }

    uint32_t known[rows][cols] {}; ///< 0 : inconnu, à envoyer
};

} // namespace od3d
