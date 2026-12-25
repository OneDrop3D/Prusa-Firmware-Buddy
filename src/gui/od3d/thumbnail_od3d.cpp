/// @file
#include "thumbnail_od3d.hpp"

namespace od3d {

void store_pixels(uint8_t *out, Rect16 rect, Rect16 part, PixelFn pixel, const void *ctx) {
    const int left = part.Left(), right = part.Right(), bottom = part.Bottom(), x0 = rect.Left(), y0 = rect.Top();
    for (int y = part.Top(); y <= bottom; ++y) {
        for (int x = left; x <= right; ++x) {
            const Color c = pixel(ctx, x - x0, y - y0);
            *out++ = c.b;
            *out++ = c.g;
            *out++ = c.r;
        }
    }
}

} // namespace od3d
