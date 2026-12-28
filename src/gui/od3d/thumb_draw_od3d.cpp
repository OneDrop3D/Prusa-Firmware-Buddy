/// @file
#include "thumb_source_od3d.hpp"

#include "style_od3d.hpp"
#include "theme_od3d.hpp"

#include <common/thumbnail_sizes.hpp>
#include <ili9488.hpp>

namespace od3d {

static_assert(thumb::source_columns == thumbnail_sizes::preview_thumbnail_width && thumb::source_lines == thumbnail_sizes::preview_thumbnail_height);

bool draw_thumb(AbstractByteReader &kept, Rect16 at, uint16_t grey_rows, uint16_t first, uint16_t rows, const ThumbTint &tint) {
    ThumbPainter painter(kept, style::thumb_back, grey_rows, tint);
    if (first >= at.Height() || !style::screen_rect.Contain(at) || !painter.open(at.Width(), at.Height())) {
        return false;
    }
    const uint16_t count = rows ? std::min<uint16_t>(rows, at.Height() - first) : at.Height() - first;
    const Rect16 part(at.Left(), at.Top() + first, at.Width(), count);
    struct Job {
        ThumbPainter &painter;
        uint16_t skip; ///< lignes au-dessus de part, décodées sans être envoyées
    } job { painter, first };
    // style-debut: vignette d'un G-code, lue et envoyée bande par bande (fenêtre directe)
    ili9488_draw_bands(
        part, [](const void *ctx, uint8_t *out, Rect16 band) {
            Job &j = *static_cast<Job *>(const_cast<void *>(ctx));
            for (; j.skip; --j.skip) {
                j.painter.row(out); // la ligne suivante la recouvre
            }
            for (int y = 0; y < band.Height(); ++y) {
                j.painter.row(out + y * band.Width() * 3);
            }
            theme::finish(out, band); // un point tombé sur une couleur clé : ce qu'elle montre là, comme draw_computed
        },
        &job);
    // style-fin
    return true;
}

} // namespace od3d
