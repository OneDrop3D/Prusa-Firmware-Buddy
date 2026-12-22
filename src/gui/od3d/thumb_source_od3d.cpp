/// @file
#include "thumb_source_od3d.hpp"

#include <buddy/usb_ahead_od3d.hpp>
#include <feature/od3d/plate_od3d.hpp>
#include <filename_type.hpp>
#include <gcode_buffer.hpp>
#include <timing.h>

namespace od3d {

namespace {

    /// PlainGcodeReader et PrusaPackGcodeReader en dérivent ; ClosedReader seul non, mais il n'est pas ouvert
    GcodeReaderCommon &common(AnyGcodeFormatReader &gcode) {
        return *static_cast<GcodeReaderCommon *>(gcode.get());
    }

    /// Un .bgcode se lit en sautant de bloc en bloc, et newlib jette son tampon à chaque saut : 64 octets suffisent, FatFS
    /// garde le secteur courant
    constexpr size_t seek_buffer = 64;

} // namespace

bool read_info_lines(AnyGcodeFormatReader &gcode, print_info::FileInfo &info, uint32_t us) {
    const uint32_t start = ticks_us();
    GcodeBuffer buffer;
    do {
        if (gcode->stream_get_line(buffer, IGcodeReader::Continuations::Discard) != IGcodeReader::Result_t::RESULT_OK) {
            return true;
        }
        info.cold_sheet |= plate::is_cold_sheet({ buffer.line.c_str(), buffer.line.len() });
        const auto [name, value] = buffer.line.parse_metadata();
        if (name.begin != nullptr && value.begin != nullptr) {
            print_info::parse_metadata(info, std::string_view(&*name.begin, name.len()), std::string_view(&*value.begin, value.len()));
        }
    } while (ticks_us() - start < us);
    return false;
}

bool ThumbSource::begin(const char *path) {
    close();
    {
        const usb_ahead::Scope ahead; // la recherche dans le dossier seulement
        if (!gcode.open(path)) {
            return false;
        }
    }
    binary = filename_is_bgcode(path);
    common(gcode).set_read_buffer(binary ? seek_buffer : read_buffer); // un .gcode se lit d'un trait
    return true;
}

ThumbSource::Step ThumbSource::infos(uint32_t us, print_info::FileInfo &out) {
    if (!gcode.is_open()) {
        return Step::unreadable;
    }
    if (reading != Reading::infos) {
        reducer.reset();
        if (binary) {
            common(gcode).set_read_buffer(seek_buffer);
        }
        out = {};
        if (!gcode->stream_metadata_start()) {
            reading = Reading::nothing;
            return Step::unreadable;
        }
        reading = Reading::infos;
    }
    if (!read_info_lines(gcode, out, us)) {
        return Step::more;
    }
    reading = Reading::nothing;
    return Step::done;
}

ThumbSource::Step ThumbSource::image(ThumbSize size, uint32_t us, Sink &out) {
    if (!gcode.is_open()) {
        return Step::unreadable;
    }
    const uint32_t start = ticks_us();
    if (reading != Reading::image) {
        reducer.reset();
        if (binary) {
            common(gcode).set_read_buffer(seek_buffer);
        }
        AbstractByteReader *qoi = gcode->stream_thumbnail_start(thumb::source_columns, thumb::source_lines, IGcodeReader::ImgType::QOI);
        if (!qoi) {
            // Le lecteur ne distingue pas une vignette absente d'une clé retirée : le début du fichier se relit-il ?
            reading = Reading::nothing;
            return gcode->stream_metadata_start() ? Step::no_image : Step::unreadable;
        }
        if (binary) {
            common(gcode).set_stream_buffer(read_buffer); // sinon secteur par secteur : plus lent, même image
        }
        reducer.emplace(*qoi, size, out, cells);
        reading = Reading::image;
    }
    Step step;
    do {
        step = reducer->step();
    } while (step == Step::more && ticks_us() - start < us);
    if (step != Step::more) {
        reducer.reset();
        reading = Reading::nothing;
    }
    return step;
}

void ThumbSource::close() {
    reducer.reset();
    reading = Reading::nothing;
    gcode.close();
}

} // namespace od3d
