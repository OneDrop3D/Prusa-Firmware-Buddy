/// @file
/// OneDrop3D (mode stylo, doc/od3d/STYLO.md §1.3) : un fichier stylo écrit par PrintForge avec ses vignettes (des
/// commentaires entre l'en-tête et M862.3) reste un fichier stylo : M862 lus comme sans elles, durée lue, stylos de
/// « Avant l'impression » lus avant la première vignette, vignette d'aperçu reconnue comme le fait GCodeInfo
#include <gcode_info.hpp>
#include <gcode_reader_any.hpp>
#include <gcode_reader_plaintext.hpp>
#include <gui/od3d/print_info_od3d.hpp>
#include <option/has_od3d_stylo.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <fstream>
#include <string>
#include <string_view>

namespace {

constexpr const char *pen_file = "od3d_stylo_vignettes.gcode"; ///< tests/vignette.mjs de PrintForge : 3 stylos, 3 vignettes
constexpr const char *pen_file_bare = "od3d_stylo_sans_vignettes.gcode"; ///< le même, ses blocs retirés par l'essai

/// Le fichier de PrintForge sans ses blocs de vignettes (« ; thumbnail… begin » à « ; thumbnail… end »)
void write_bare() {
    std::ifstream in(pen_file);
    std::ofstream out(pen_file_bare, std::ofstream::binary);
    bool block = false;
    for (std::string line; std::getline(in, line);) {
        const bool begin = line.starts_with("; thumbnail begin ") || line.starts_with("; thumbnail_QOI begin ");
        if (!block && !begin) {
            out << line << '\n';
        }
        block = (block || begin) && !(line == "; thumbnail end" || line == "; thumbnail_QOI end");
    }
}

void load(const char *filename, GCodeInfo &info) {
    AnyGcodeFormatReader reader(filename);
    REQUIRE(reader.is_open());
    info.load(*reader.get());
}

} // namespace

TEST_CASE("od3d: a PrintForge pen file with thumbnails is still a pen file") {
    write_bare();
    GCodeInfo with, bare;
    load(pen_file, with);
    load(pen_file_bare, bare);
    CHECK(with.is_loaded());
    CHECK(with.is_od3d_stylo()); // M862.6 P"OD3D Stylo", après 260 lignes de vignettes
    CHECK(bare.is_od3d_stylo());
    // Les contrôles des M862 (modèle, fonctions) : les mêmes qu'avec le fichier sans vignettes
    CHECK(with.info().failed_gcode_checks == bare.info().failed_gcode_checks);
    CHECK(with.info().failed_gcode_checks.test(buddy::gcode_compatibility::GeneralCheck::unsupported_features) == !HAS_OD3D_STYLO());
    CHECK(std::string_view(with.get_printing_time().data()) == "0m 26s");
}

TEST_CASE("od3d: Before printing reads the pens of a PrintForge file before its thumbnails") {
    AnyGcodeFormatReader reader(pen_file);
    REQUIRE(reader.is_open());
    REQUIRE(reader->stream_metadata_start());
    // Comme read_metadata_lines et read_pens (screen_files_od3d.cpp), et GCodeInfo::parse_comment pour les vignettes
    od3d::print_info::FileInfo info;
    std::array<std::string, 3> names;
    std::array<uint32_t, 3> colours {};
    int pens_seen = 0, line = 0, last_pen_line = 0, first_thumbnail_line = 0;
    bool preview = false;
    GcodeBuffer buffer;
    while (reader->stream_get_line(buffer, IGcodeReader::Continuations::Discard) == IGcodeReader::Result_t::RESULT_OK) {
        ++line;
        buffer.line.skip_ws();
        if (const auto details = PlainGcodeReader::thumbnail_details(buffer.line)) {
            first_thumbnail_line = first_thumbnail_line ? first_thumbnail_line : line;
            preview = preview || details->matches(313, 173, IGcodeReader::ImgType::QOI, false); // CORE One (thumbnail_sizes.hpp)
            continue;
        }
        const auto [name, value] = buffer.line.parse_metadata();
        if (name.begin == nullptr || value.begin == nullptr) {
            continue;
        }
        const std::string_view n(&*name.begin, name.len()), v(&*value.begin, value.len());
        od3d::print_info::parse_metadata(info, n, v);
        if (od3d::print_info::Pen pen; od3d::print_info::parse_pen(n, v, pen) && pen.index < 3) {
            names[pen.index] = std::string(pen.name);
            colours[pen.index] = pen.has_colour ? pen.rgb : 0xFFFFFFFF;
            ++pens_seen;
            last_pen_line = line;
        }
    }
    CHECK(info.pens == 3);
    CHECK(info.seconds == 26);
    CHECK(pens_seen == 3);
    CHECK(names == std::array<std::string, 3> { "Noir", "Rouge", "Bleu" });
    CHECK(colours == std::array<uint32_t, 3> { 0x000000, 0xE53935, 0x1E5BD6 });
    CHECK(preview);
    CHECK(first_thumbnail_line > last_pen_line); // read_pens s'arrête au dernier stylo : il ne lit pas les vignettes
}
