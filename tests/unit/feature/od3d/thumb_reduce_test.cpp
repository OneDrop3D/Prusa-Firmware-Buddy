/// Images gardées en mémoire externe (thumb_reduce_od3d) : réduites série par série au point près comme point par point,
/// transparentes, dessinées sur le fond du thème ; tailles sur une vignette à grain comme celles de PrusaSlicer 3
#include <gui/od3d/thumb_reduce_od3d.hpp>

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <vector>

using namespace od3d;

namespace {

using Pixels = std::vector<qoi::Pixel>;
constexpr int W = thumb::source_columns, H = thumb::source_lines;

struct Collected final : Sink {
    std::vector<std::byte> data;
    size_t limit = SIZE_MAX;
    bool write(std::span<const std::byte> bytes) override {
        data.insert(data.end(), bytes.begin(), bytes.end());
        return data.size() <= limit;
    }
};

/// Au plus chunk octets à la fois, comme un fichier
struct Source final : AbstractByteReader {
    std::vector<std::byte> data;
    size_t pos = 0;
    explicit Source(std::vector<std::byte> data)
        : data(std::move(data)) {}
    WritableBytes read(WritableBytes buffer) override {
        const size_t n = std::min(buffer.size(), data.size() - pos);
        std::copy_n(data.begin() + pos, n, buffer.begin());
        pos += n;
        return buffer.first(n);
    }
};

std::vector<std::byte> encode(const Pixels &pixels, int w, int h) {
    Collected out;
    thumb::Encoder encoder(out);
    encoder.header(w, h);
    for (const qoi::Pixel &p : pixels) {
        encoder.push(p);
    }
    REQUIRE(encoder.finish());
    return out.data;
}

/// Point par point, par le décodeur seul
Pixels decode(const std::vector<std::byte> &data, int w, int h) {
    REQUIRE(data.size() > qoi::Decoder::HEADER_SIZE);
    const std::span<const std::byte, qoi::Decoder::HEADER_SIZE> header(data.data(), qoi::Decoder::HEADER_SIZE);
    REQUIRE(qoi::Decoder::get_image_width(header) == uint32_t(w));
    REQUIRE(qoi::Decoder::get_image_height(header) == uint32_t(h));
    qoi::Decoder decoder;
    Pixels out;
    for (size_t i = header.size(); i < data.size(); ++i) {
        decoder.push(data[i]);
        while (decoder.has_pixel()) {
            out.push_back(decoder.pull_pixel());
        }
    }
    REQUIRE(out.size() == size_t(w) * h);
    return out;
}

bool same(const qoi::Pixel &a, const qoi::Pixel &b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

/// La règle, sans série ni ligne : chaque case, chaque point
Pixels by_pixel(const Pixels &source, int source_w, thumb::Scale scale, int w, int h) {
    Pixels out;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint32_t r = 0, g = 0, b = 0, a = 0, n = 0;
            for (int j = scale.first(y); j < scale.first(y + 1); ++j) {
                for (int i = scale.first(x); i < scale.first(x + 1); ++i, ++n) {
                    const qoi::Pixel &p = source[j * source_w + i];
                    r += (p.r * p.a + 127) / 255;
                    g += (p.g * p.a + 127) / 255;
                    b += (p.b * p.a + 127) / 255;
                    a += p.a;
                }
            }
            const uint8_t alpha = (a + n / 2) / n;
            const auto channel = [&](uint32_t sum) { return uint8_t(std::min<uint32_t>(255, (sum * 255 + a / 2) / a)); };
            out.push_back(alpha ? qoi::Pixel { channel(r), channel(g), channel(b), alpha } : qoi::Pixel { 0, 0, 0, 0 });
        }
    }
    return out;
}

/// Un disque ombré, aux bords lissés, sur un fond ; grain : ± quelques niveaux au hasard sur chaque point opaque
Pixels scene(bool transparent, int grain) {
    uint32_t seed = 1;
    const auto noise = [&] {
        seed = seed * 1664525 + 1013904223;
        return grain ? int((seed >> 16) % (2 * grain + 1)) - grain : 0;
    };
    Pixels out;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const int dx = x - W / 2, dy = y - H / 2, d = dx * dx + dy * dy;
            const int cover = std::clamp((70 * 70 - d) + 128, 0, 255); // bord de ~2 points
            const int shade = 120 + (dx / 2 - dy / 3) / 12 * 12 + noise();
            const auto mix = [&](int over, int under) { return uint8_t(std::clamp(transparent ? over : (over * cover + (under + noise()) * (255 - cover)) / 255, 0, 255)); };
            const qoi::Pixel p { mix(shade + 90, 92), mix(shade, 92), mix(shade / 3, 92), uint8_t(transparent ? cover : 255) };
            out.push_back(p.a ? p : qoi::Pixel { 0, 0, 0, 0 });
        }
    }
    return out;
}

std::vector<std::byte> reduce(const std::vector<std::byte> &source, ThumbSize size) {
    Source in(source);
    Collected out;
    std::vector<thumb::Cell> cells(thumb::width(size));
    ThumbReducer reducer(in, size, out, cells);
    ThumbReducer::Step step;
    while ((step = reducer.step()) == ThumbReducer::Step::more) {
    }
    REQUIRE(step == ThumbReducer::Step::done);
    return out.data;
}

} // namespace

TEST_CASE("images gardées : tailles du contrat") {
    CHECK((thumb::width(ThumbSize::grid) == 104 && thumb::height(ThumbSize::grid) == 57));
    CHECK((thumb::width(ThumbSize::printing) == 156 && thumb::height(ThumbSize::printing) == 86));
    CHECK((thumb::width(ThumbSize::home) == 176 && thumb::height(ThumbSize::home) == 97));
    CHECK((thumb::preview_scale.of(104) == 62 && thumb::preview_scale.of(57) == 34));
}

TEST_CASE("images gardées : l'encodeur rend chaque point, opaque ou non") {
    for (const bool transparent : { false, true }) {
        for (const int grain : { 0, 3 }) {
            const Pixels pixels = scene(transparent, grain);
            const Pixels back = decode(encode(pixels, W, H), W, H);
            CHECK(std::equal(back.begin(), back.end(), pixels.begin(), pixels.end(), same));
        }
    }
}

TEST_CASE("images gardées : réduites série par série, identiques au point près") {
    for (const bool transparent : { false, true }) {
        const Pixels pixels = scene(transparent, 0);
        const auto source = encode(pixels, W, H);
        for (const ThumbSize size : { ThumbSize::grid, ThumbSize::printing, ThumbSize::home }) {
            const int w = thumb::width(size), h = thumb::height(size);
            const Pixels got = decode(reduce(source, size), w, h), want = by_pixel(pixels, W, thumb::scale(size), w, h);
            CHECK(std::equal(got.begin(), got.end(), want.begin(), want.end(), same));
        }
    }
}

TEST_CASE("images gardées : coupée, pas un QOI, d'une autre taille, refusée") {
    using Step = ThumbReducer::Step;
    const auto last = [](std::vector<std::byte> data, size_t limit = SIZE_MAX) {
        Source in(std::move(data));
        Collected out;
        out.limit = limit;
        std::vector<thumb::Cell> cells(thumb::width(ThumbSize::home));
        ThumbReducer reducer(in, ThumbSize::home, out, cells);
        Step step;
        while ((step = reducer.step()) == Step::more) {
        }
        return step;
    };
    const auto source = encode(scene(true, 0), W, H);
    CHECK(last(source) == Step::done);
    CHECK(last(source, 1000) == Step::unreadable);
    CHECK(last({ source.begin(), source.begin() + source.size() / 2 }) == Step::unreadable);
    CHECK(last({ source.begin(), source.begin() + 10 }) == Step::no_image);
    CHECK(last(std::vector<std::byte>(20000, std::byte(0x89))) == Step::no_image);
    CHECK(last(encode(Pixels(100, { 1, 2, 3, 255 }), 10, 10)) == Step::no_image);
}

TEST_CASE("images gardées : dessinées sur le fond du thème, grisées en haut, réduites de 3/5") {
    const Color back = Color::from_rgb(0x22, 0x24, 0x2A);
    const Pixels pixels = scene(true, 0);
    const auto grid = reduce(encode(pixels, W, H), ThumbSize::grid);
    const Pixels kept = decode(grid, 104, 57);
    const auto drawn = [&](const std::vector<std::byte> &data, int w, int h, int grey) {
        Source in(data);
        ThumbPainter painter(in, back, grey);
        REQUIRE(painter.open(w, h));
        std::vector<uint8_t> out(w * h * 3);
        for (int y = 0; y < h; ++y) {
            CHECK(painter.row(&out[y * w * 3]));
        }
        return out;
    };
    const auto check = [&](const std::vector<uint8_t> &out, const Pixels &from, int w, int grey) {
        size_t wrong = 0;
        for (size_t i = 0; i < from.size(); ++i) {
            qoi::Pixel p = from[i];
            if (int(i) / w < grey) {
                p.r = p.g = p.b = (p.r * 77 + p.g * 150 + p.b * 29) >> 9;
            }
            const auto mixed = [&](int under, int over) { return (under * (255 - p.a) + over * p.a + 127) / 255; };
            wrong += out[i * 3] != mixed(back.b, p.b) || out[i * 3 + 1] != mixed(back.g, p.g) || out[i * 3 + 2] != mixed(back.r, p.r);
        }
        CHECK(wrong == 0);
    };
    const auto plain = drawn(grid, 104, 57, 0);
    check(plain, kept, 104, 0);
    CHECK((plain[0] == back.b && plain[1] == back.g && plain[2] == back.r)); // le fond, exactement : le puits ne change pas
    const auto grey = drawn(grid, 104, 57, 30);
    check(grey, kept, 104, 30);
    CHECK(std::equal(grey.begin(), grey.begin() + 3, plain.begin())); // le fond n'est pas grisé
    check(drawn(grid, 62, 34, 0), by_pixel(kept, 104, thumb::preview_scale, 62, 34), 62, 0);

    Source other(grid);
    CHECK_FALSE(ThumbPainter(other, back, 0).open(156, 86));

    // Coupée : le reste est du fond, pas les octets d'avant
    Source cut({ grid.begin(), grid.begin() + 200 });
    ThumbPainter painter(cut, back, 0);
    REQUIRE(painter.open(104, 57));
    std::vector<uint8_t> row(104 * 3);
    bool whole = true;
    for (int y = 0; y < 57; ++y) {
        std::ranges::fill(row, 0xEE);
        whole = painter.row(row.data());
    }
    CHECK_FALSE(whole);
    CHECK((row[0] == back.b && row[311] == back.r));
}

TEST_CASE("images gardées : printing et home tiennent dans 3 blocs, même avec du grain") {
    constexpr size_t block = 4096, headers = 256;
    for (const bool transparent : { false, true }) {
        for (const int grain : { 0, 2, 4, 8 }) {
            const auto source = encode(scene(transparent, grain), W, H);
            const size_t grid = reduce(source, ThumbSize::grid).size(), printing = reduce(source, ThumbSize::printing).size(), home = reduce(source, ThumbSize::home).size();
            CAPTURE(transparent, grain, source.size(), grid, printing, home);
            CHECK(grid <= block - headers);
            CHECK(printing + home <= 3 * block - headers);
        }
    }
}
