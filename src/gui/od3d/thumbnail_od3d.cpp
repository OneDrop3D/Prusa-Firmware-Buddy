/// @file
#include "thumbnail_od3d.hpp"

namespace od3d {

void store_pixels(uint8_t *out, Rect16 rect, Rect16 part, PixelFn pixel, const void *ctx) {
    for (int y = part.Top(); y <= part.Bottom(); ++y) {
        for (int x = part.Left(); x <= part.Right(); ++x) {
            const Color c = pixel(ctx, x - rect.Left(), y - rect.Top());
            *out++ = c.b;
            *out++ = c.g;
            *out++ = c.r;
        }
    }
}

} // namespace od3d
