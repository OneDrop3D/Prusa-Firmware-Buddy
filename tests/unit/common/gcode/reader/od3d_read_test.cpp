/// OneDrop3D (AUDIT_PERF_IMPRIMER.md, P-01 et P-03) : un G-code s'ouvre d'abord (une seule recherche dans le dossier) sans
/// changer l'ouverture d'un envoi en cours ; la vignette se lit pareil après le passage au tampon recalé sur les secteurs.
/// Mode stylo : les vignettes d'un fichier de PrintForge, lues comme l'imprimante
#include "test_files.hpp"

#include <gcode_reader_any.hpp>
#include <common/thumbnail_sizes.hpp>
#include <gui/qoi_decoder.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <string>
#include <span>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

/// Octets de la vignette d'aperçu (QOI) du fichier. realigned : cherchée avec un tampon de 64 octets, lue ensuite avec
/// 4 Ko recalés sur le secteur, comme la grille des fichiers
std::vector<std::byte> preview_bytes(const char *filename, bool realigned) {
    AnyGcodeFormatReader reader(filename);
    REQUIRE(reader.is_open());
    auto *common = static_cast<GcodeReaderCommon *>(reader.get());
    if (realigned) {
        common->set_read_buffer(64);
    }
    AbstractByteReader *thumbnail = reader->stream_thumbnail_start(thumbnail_sizes::preview_thumbnail_width, thumbnail_sizes::preview_thumbnail_height, IGcodeReader::ImgType::QOI);
    REQUIRE(thumbnail != nullptr);
    if (realigned) {
        REQUIRE(common->set_stream_buffer(4096));
    }
    std::vector<std::byte> bytes;
    std::array<std::byte, 61> chunk; // pas un diviseur de 512 : des lectures à cheval sur deux secteurs
    for (auto got = thumbnail->read(chunk); !got.empty(); got = thumbnail->read(chunk)) {
        bytes.insert(bytes.end(), got.begin(), got.end());
    }
    return bytes;
}

} // namespace

TEST_CASE("od3d: start of the sector of a read position", "[GcodeReader]") {
    STATIC_REQUIRE(GcodeReaderCommon::sector_start(0) == 0);
    STATIC_REQUIRE(GcodeReaderCommon::sector_start(511) == 0);
    STATIC_REQUIRE(GcodeReaderCommon::sector_start(512) == 512);
    STATIC_REQUIRE(GcodeReaderCommon::sector_start(4097) == 4096);
}

TEST_CASE("od3d: a thumbnail reads the same after the buffer is realigned", "[GcodeReader]") {
    for (const char *filename : { NEW_BINARY, NEW_PLAIN }) {
        SECTION(filename) {
            const std::vector<std::byte> plain = preview_bytes(filename, false);
            CHECK(plain.size() > 512);
            CHECK(preview_bytes(filename, true) == plain);
        }
    }
}

TEST_CASE("od3d: a transfer in progress opens its partial file", "[GcodeReader]") {
    // Comme un envoi par le réseau : un dossier au nom du G-code, le fichier partiel dedans
    char name[L_tmpnam + 16];
    REQUIRE(tmpnam(name) != nullptr);
    strcat(name, ".gcode");
    REQUIRE(mkdir(name, 0700) == 0);
    const std::string partial = std::string(name) + "/" + transfers::partial_filename;
    {
        FILE *f = fopen(partial.c_str(), "wb");
        REQUIRE(f != nullptr);
        fputs("G28 ; partial\n", f);
        fclose(f);
    }
    {
        AnyGcodeFormatReader reader(name);
        REQUIRE(reader.is_open());
        REQUIRE(reader->stream_gcode_start() == IGcodeReader::Result_t::RESULT_OK);
        GcodeBuffer buffer;
        REQUIRE(reader->stream_get_line(buffer, IGcodeReader::Continuations::Discard) == IGcodeReader::Result_t::RESULT_OK);
        CHECK(std::string_view(buffer.line.begin, buffer.line.end).starts_with("G28"));
    }
    unlink(partial.c_str());
    rmdir(name);
}

TEST_CASE("od3d: a missing file does not open", "[GcodeReader]") {
    AnyGcodeFormatReader reader("od3d_missing_file.gcode");
    CHECK_FALSE(reader.is_open());
}

/// Mode stylo (doc/od3d/STYLO.md §1.3) : un fichier écrit par PrintForge (tests/vignette.mjs, 3 stylos : cadre noir, « Bonjour »
/// rouge, cercle bleu), ses vignettes lues comme l'imprimante. Tailles de la CORE One (thumbnail_sizes.hpp, grand écran) :
/// les essais sont compilés comme une MINI
TEST_CASE("od3d: the drawing of a PrintForge pen file, read like the printer", "[GcodeReader]") {
    constexpr const char *pen_file = "od3d_stylo_vignettes.gcode";
    constexpr uint16_t w = 313, h = 173;
    const auto bytes_of = [](AbstractByteReader *thumbnail) {
        std::vector<std::byte> bytes;
        std::array<std::byte, 61> chunk;
        for (auto got = thumbnail->read(chunk); !got.empty(); got = thumbnail->read(chunk)) {
            bytes.insert(bytes.end(), got.begin(), got.end());
        }
        return bytes;
    };
    const auto be32 = [](const std::vector<std::byte> &b, size_t at) {
        return std::to_integer<uint32_t>(b[at]) << 24 | std::to_integer<uint32_t>(b[at + 1]) << 16 | std::to_integer<uint32_t>(b[at + 2]) << 8 | std::to_integer<uint32_t>(b[at + 3]);
    };
    AnyGcodeFormatReader reader(pen_file);
    REQUIRE(reader.is_open());

    SECTION("the 313 x 173 QOI of our screens (big_thumb::start), every pixel through the decoder of the screen") {
        AbstractByteReader *thumbnail = reader->stream_thumbnail_start(w, h, IGcodeReader::ImgType::QOI);
        REQUIRE(thumbnail != nullptr);
        const std::vector<std::byte> bytes = bytes_of(thumbnail);
        REQUIRE(bytes.size() > qoi::Decoder::HEADER_SIZE);
        CHECK(std::memcmp(bytes.data(), "qoif", 4) == 0);
        const std::span<const std::byte, qoi::Decoder::HEADER_SIZE> header(bytes.data(), qoi::Decoder::HEADER_SIZE);
        REQUIRE(qoi::Decoder::get_image_width(header) == w);
        REQUIRE(qoi::Decoder::get_image_height(header) == h);
        // Comme ScaledQoiReader::decode_band : des octets jusqu'au pixel suivant
        qoi::Decoder decoder;
        std::vector<qoi::Pixel> pixels;
        size_t at = qoi::Decoder::HEADER_SIZE;
        while (pixels.size() < size_t(w) * h) {
            while (!decoder.has_pixel() && !decoder.is_error() && at < bytes.size()) {
                decoder.push(bytes[at++]);
            }
            if (!decoder.has_pixel()) {
                break;
            }
            pixels.push_back(decoder.pull_pixel());
        }
        REQUIRE(pixels.size() == size_t(w) * h);
        const auto px = [&](int x, int y) { return pixels[y * w + x]; };
        // Cadrée sur le dessin (PrintForge) : la feuille blanche sur toute la hauteur, transparente sur les côtés ; au-dessus
        // du dessin, blanche
        CHECK(px(0, h / 2).a == 0);
        CHECK(px(w - 1, h / 2).a == 0);
        CHECK((px(w / 2, 6).a == 255 && px(w / 2, 6).r == 255 && px(w / 2, 6).g == 255 && px(w / 2, 6).b == 255));
        size_t sheet = 0, black = 0, red = 0, blue = 0;
        for (const qoi::Pixel &p : pixels) {
            sheet += p.a == 255;
            black += p.a == 255 && p.r < 64 && p.g < 64 && p.b < 64;
            red += p.a == 255 && p.r > 160 && p.g < 110 && p.b < 110;
            blue += p.a == 255 && p.b > 160 && p.r < 90;
        }
        CHECK(sheet > size_t(w) * h / 2); // la feuille, plus de la moitié de l'image (30 275 pixels)
        CHECK(black > 100); // le cadre (feutre fin), et là où les encres se croisent (496 pixels)
        CHECK(red > 100); // « Bonjour » au marqueur (517)
        CHECK(blue > 100); // le cercle au feutre large (286)
    }

    SECTION("the PNG of PrusaLink and Prusa Connect") {
        constexpr std::array<std::byte, 8> png { std::byte(137), std::byte('P'), std::byte('N'), std::byte('G'), std::byte(13), std::byte(10), std::byte(26), std::byte(10) };
        // /thumb/s : 16 x 16 exactement (previews.cpp)
        AbstractByteReader *icon = reader->stream_thumbnail_start(16, 16, IGcodeReader::ImgType::PNG);
        REQUIRE(icon != nullptr);
        std::vector<std::byte> bytes = bytes_of(icon);
        REQUIRE(bytes.size() > 24);
        CHECK(std::equal(png.begin(), png.end(), bytes.begin()));
        CHECK((be32(bytes, 16) == 16 && be32(bytes, 20) == 16));
        // /thumb/l et Connect (render.cpp) : le premier PNG de 17 x 17 ou plus
        AbstractByteReader *large = reader->stream_thumbnail_start(17, 17, IGcodeReader::ImgType::PNG, true);
        REQUIRE(large != nullptr);
        bytes = bytes_of(large);
        REQUIRE(bytes.size() > 24);
        CHECK(std::equal(png.begin(), png.end(), bytes.begin()));
        CHECK((be32(bytes, 16) == 380 && be32(bytes, 20) == 285));
    }

    SECTION("no 480 x 240 nor 440 x 240: only the Printing screen of Prusa, replaced by ours, would read them") {
        CHECK(reader->stream_thumbnail_start(480, 240, IGcodeReader::ImgType::QOI) == nullptr);
        CHECK(reader->stream_thumbnail_start(440, 240, IGcodeReader::ImgType::QOI) == nullptr);
    }
}
