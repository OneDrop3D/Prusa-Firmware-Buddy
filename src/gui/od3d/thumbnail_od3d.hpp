/// @file
/// OneDrop3D : images calculées (bobines, courbes, contours), envoyées à l'écran sans rien garder
#pragma once

#include <cstdint>
#include <Rect16.h>
#include <utils/color.hpp>

namespace od3d {

/// Pixel (x, y) d'une image calculée (bobines, anneau qui tourne, courbes, contours), relatif à l'image
using PixelFn = Color (*)(const void *ctx, int x, int y);

/// Pixels de part (absolu, dans rect) de l'image pixel posée en rect, ligne par ligne, en octets de l'afficheur
/// (bleu, vert, rouge : comme display::fill_rect) dans out
void store_pixels(uint8_t *out, Rect16 rect, Rect16 part, PixelFn pixel, const void *ctx);

/// Image calculée envoyée à l'écran par le tampon de l'afficheur, quelques lignes à la fois, sans effacement préalable
/// (pas de clignotement). Retour du 23/11 (« dans l'Atelier, d'abord les bobines puis le reste ») : elle passait par un
/// flux QOI codé puis décodé et mélangé au fond, les deux tiers du calcul des bobines. Défini dans widgets_od3d.cpp.
void draw_computed(Rect16 rect, PixelFn pixel, const void *ctx);

/// Dessine dans rect l'image f(x, y) → Color (x, y relatifs à rect)
template <class F>
void draw_pixels(Rect16 rect, const F &f) {
    draw_computed(rect, [](const void *ctx, int x, int y) { return (*static_cast<const F *>(ctx))(x, y); }, &f);
}

} // namespace od3d
