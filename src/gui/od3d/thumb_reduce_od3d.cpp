/// @file
#include "thumb_reduce_od3d.hpp"

#include <algorithm>
#include <cstring>
#include <utility>

namespace od3d {

namespace thumb {

    namespace {

        constexpr std::array<std::byte, 4> magic { std::byte('q'), std::byte('o'), std::byte('i'), std::byte('f') };

        bool same(const qoi::Pixel &a, const qoi::Pixel &b) {
            return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
        }

        /// Couleur moyenne d'une case de poids n
        qoi::Pixel average(const Cell &c, uint32_t n) {
            const uint8_t a = (c.a + n / 2) / n;
            if (a == 0) {
                return { 0, 0, 0, 0 };
            }
            const auto channel = [&](uint32_t sum) { return uint8_t(std::min<uint32_t>((sum * 255 + c.a / 2) / c.a, 255)); };
            return { channel(c.r), channel(c.g), channel(c.b), a };
        }

    } // namespace

    bool Runs::open(uint16_t &w, uint16_t &h) {
        std::array<std::byte, qoi::Decoder::HEADER_SIZE> header;
        if (source.read(header).size() != header.size() || !std::equal(magic.begin(), magic.end(), header.begin())) {
            return false;
        }
        const uint32_t width = qoi::Decoder::get_image_width(header), height = qoi::Decoder::get_image_height(header);
        w = std::min<uint32_t>(width, UINT16_MAX);
        h = std::min<uint32_t>(height, UINT16_MAX);
        return true;
    }

    bool Runs::next(qoi::Pixel &pixel, uint16_t &n) {
        while (!decoder.has_pixel()) {
            if (decoder.is_error()) {
                return false;
            }
            if (pos == len) {
                pos = 0;
                len = source.read(input).size();
                if (len == 0) {
                    return false;
                }
            }
            decoder.push(input[pos++]);
        }
        pixel = decoder.pull_run(n);
        return true;
    }

    bool Rows::next() {
        uint8_t left = scale.den;
        for (Cell &c : cells) {
            const uint32_t weight = carried * scale.den;
            c.r = c.rest.r * weight;
            c.g = c.rest.g * weight;
            c.b = c.rest.b * weight;
            c.a = c.rest.a * weight;
        }
        left -= std::exchange(carried, 0);
        while (left) {
            const uint8_t part = std::min(scale.num, left);
            left -= part;
            carried = scale.num - part;
            if (!line(part, carried)) {
                return false;
            }
        }
        return true;
    }

    bool Rows::line(uint8_t weight, bool keep) {
        const uint32_t end_of_line = uint32_t(source_w) * scale.num;
        uint32_t x = 0, edge = scale.den; // edge : fin de la case col
        uint16_t r = 0, g = 0, b = 0, a = 0; // la case col, sur cette ligne
        for (uint16_t col = 0; x < end_of_line;) {
            qoi::Pixel p;
            uint16_t n = (end_of_line - x) / scale.num;
            if (!runs.next(p, n)) {
                return false;
            }
            const uint32_t end = x + uint32_t(n) * scale.num;
            const auto weighted = [&](uint8_t c) { return p.a == 255 ? c : uint8_t((c * p.a + 127) / 255); };
            const uint8_t pr = weighted(p.r), pg = weighted(p.g), pb = weighted(p.b);
            while (x < end && col < cells.size()) {
                const uint32_t stop = std::min(end, edge);
                const uint8_t units = stop - x;
                r += pr * units;
                g += pg * units;
                b += pb * units;
                a += p.a * units;
                x = stop;
                if (x < edge) {
                    break;
                }
                Cell &c = cells[col++];
                edge += scale.den;
                c.r += r * weight;
                c.g += g * weight;
                c.b += b * weight;
                c.a += a * weight;
                if (keep) {
                    const auto mean = [&](uint16_t sum) { return uint8_t((sum + scale.den / 2) / scale.den); };
                    c.rest = { mean(r), mean(g), mean(b), mean(a) };
                }
                r = g = b = a = 0;
            }
            x = end; // les derniers points de la source, moins d'une case, sont laissés
        }
        return true;
    }

    void Encoder::header(uint16_t w, uint16_t h) {
        for (const std::byte b : magic) {
            put(uint8_t(b));
        }
        for (const uint16_t side : { w, h }) {
            put(0);
            put(0);
            put(side >> 8);
            put(side);
        }
        put(4); // rouge, vert, bleu, opacité
        put(0);
    }

    void Encoder::push(qoi::Pixel p, uint16_t n) {
        if (!same(p, prev)) {
            encode(p);
            --n;
        }
        for (; n; --n) {
            if (++run == 62) {
                flush_run();
            }
        }
    }

    void Encoder::encode(qoi::Pixel p) {
        flush_run();
        const uint8_t h = (p.r * 3 + p.g * 5 + p.b * 7 + p.a * 11) & 0x3f;
        if (same(index[h], p)) {
            put(h); // QOI_OP_INDEX
        } else {
            index[h] = p;
            const int dr = int8_t(p.r - prev.r), dg = int8_t(p.g - prev.g), db = int8_t(p.b - prev.b); // modulo 256
            const int dr_dg = dr - dg, db_dg = db - dg;
            if (p.a != prev.a) {
                put(0xff); // QOI_OP_RGBA
                put(p.r);
                put(p.g);
                put(p.b);
                put(p.a);
            } else if (dr >= -2 && dr <= 1 && dg >= -2 && dg <= 1 && db >= -2 && db <= 1) {
                put(0x40 | (dr + 2) << 4 | (dg + 2) << 2 | (db + 2)); // QOI_OP_DIFF
            } else if (dg >= -32 && dg <= 31 && dr_dg >= -8 && dr_dg <= 7 && db_dg >= -8 && db_dg <= 7) {
                put(0x80 | (dg + 32)); // QOI_OP_LUMA
                put((dr_dg + 8) << 4 | (db_dg + 8));
            } else {
                put(0xfe); // QOI_OP_RGB
                put(p.r);
                put(p.g);
                put(p.b);
            }
        }
        prev = p;
    }

    bool Encoder::finish() {
        flush_run();
        flush();
        return !refused;
    }

    void Encoder::flush_run() {
        if (run) {
            put(0xc0 | (run - 1)); // QOI_OP_RUN
            run = 0;
        }
    }

    void Encoder::put(uint8_t byte) {
        output[used++] = std::byte(byte);
        if (used == output.size()) {
            flush();
        }
    }

    void Encoder::flush() {
        if (used && !refused) {
            refused = !sink.write(std::span(output).first(used));
        }
        written += used;
        used = 0;
    }

} // namespace thumb

ThumbReducer::Step ThumbReducer::step() {
    if (!opened) {
        uint16_t w = 0, h = 0;
        if (!runs.open(w, h) || w != thumb::source_columns || h != thumb::source_lines) {
            return Step::no_image;
        }
        opened = true;
        encoder.header(thumb::width(size), thumb::height(size));
    }
    if (!rows.next()) {
        return Step::unreadable;
    }
    // Le grain des vignettes de PrusaSlicer 3 triple la taille : au-delà du budget à cette hauteur (un cinquième d'avance, un
    // objet n'est pas étalé), les points voisins presque pareils prennent leur milieu ; sous le budget, l'image reste exacte
    const uint16_t w = thumb::width(size);
    const uint32_t h = thumb::height(size), allowed = thumb::budget(size) * (4 * y + h) / (5 * h);
    if (encoder.size() > allowed && spread < thumb::max_spread) {
        spread += thumb::spread_step;
    }
    for (uint16_t x = 0; x < w;) {
        qoi::Pixel low = thumb::average(cells[x], rows.area()), high = low;
        const uint16_t start = x++;
        for (; x < w; ++x) {
            const qoi::Pixel p = thumb::average(cells[x], rows.area());
            const qoi::Pixel l { std::min(low.r, p.r), std::min(low.g, p.g), std::min(low.b, p.b), low.a };
            const qoi::Pixel u { std::max(high.r, p.r), std::max(high.g, p.g), std::max(high.b, p.b), low.a };
            if (p.a != low.a || u.r - l.r > spread || u.g - l.g > spread || u.b - l.b > spread) {
                break;
            }
            low = l;
            high = u;
        }
        encoder.push({ uint8_t((low.r + high.r) / 2), uint8_t((low.g + high.g) / 2), uint8_t((low.b + high.b) / 2), low.a }, x - start);
    }
    ++y;
    if (y == thumb::height(size)) {
        return encoder.finish() ? Step::done : Step::unreadable;
    }
    return encoder.ok() ? Step::more : Step::unreadable;
}

bool ThumbPainter::open(uint16_t to_w, uint16_t to_h) {
    uint16_t kept_w = 0, kept_h = 0;
    if (!runs.open(kept_w, kept_h)) {
        return false;
    }
    w = to_w;
    if (kept_w == to_w && kept_h == to_h) {
        return true;
    }
    if (thumb::preview_scale.of(kept_w) == to_w && thumb::preview_scale.of(kept_h) == to_h && to_w <= cells.size()) {
        reduced.emplace(runs, thumb::preview_scale, kept_w, std::span(cells).first(to_w));
        return true;
    }
    return false;
}

bool ThumbPainter::row(uint8_t *out) {
    uint8_t *const end = out + 3 * w;
    if (reduced) {
        failed = failed || !reduced->next();
        for (uint16_t x = 0; x < w && !failed; ++x) {
            put(out, thumb::average(cells[x], reduced->area()), 1);
        }
    }
    while (out < end) {
        qoi::Pixel p { 0, 0, 0, 0 };
        uint16_t n = (end - out) / 3;
        failed = failed || !runs.next(p, n);
        put(out, p, n);
    }
    ++y;
    return !failed;
}

void ThumbPainter::put(uint8_t *&out, qoi::Pixel p, uint16_t n) const {
    p = tint.apply(p);
    if (y < grey_rows) {
        p.r = p.g = p.b = (p.r * 77 + p.g * 150 + p.b * 29) >> 9; // luminance, puis moitié
    }
    const auto mixed = [&](uint8_t under, uint8_t over) { return uint8_t((under * (255 - p.a) + over * p.a + 127) / 255); };
    const uint8_t b = mixed(back.b, p.b), g = mixed(back.g, p.g), r = mixed(back.r, p.r);
    for (; n; --n) {
        *out++ = b;
        *out++ = g;
        *out++ = r;
    }
}

} // namespace od3d
