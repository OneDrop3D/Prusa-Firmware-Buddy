/// OneDrop3D (images du 22/12) : ThumbSource, un G-code ouvert une fois pour ses métadonnées et ses trois images, par
/// tranches, dans n'importe quel ordre
#include <catch2/catch_test_macros.hpp>
#include <filesystem> // avant nos en-têtes : les macros d'i18n.h cassent le libintl.h de Linux
#include <vector>

#include <buddy/usb_ahead_od3d.hpp>
#include <gui/od3d/thumb_source_od3d.hpp>
#include <timing.h>

namespace {
uint32_t now_us = 0;
uint32_t slice_step_us = 0; ///< temps ajouté à chaque lecture de l'heure
} // namespace

extern "C" uint32_t ticks_us() {
    return now_us += slice_step_us;
}

od3d::usb_ahead::Scope::Scope(std::span<uint8_t>) {}
od3d::usb_ahead::Scope::~Scope() {}

using namespace od3d;

namespace {

struct Collected final : Sink {
    std::vector<std::byte> data;
    bool write(std::span<const std::byte> bytes) override {
        data.insert(data.end(), bytes.begin(), bytes.end());
        return true;
    }
};

using Step = ThumbSource::Step;
using Cells = std::vector<thumb::Cell>;

/// Toute l'image, et le nombre de tranches
std::pair<std::vector<std::byte>, int> image(ThumbSource &source, ThumbSize size, uint32_t us) {
    Collected out;
    int slices = 1;
    Step step;
    for (; (step = source.image(size, us, out)) == Step::more; ++slices) {
    }
    REQUIRE(step == Step::done);
    return { out.data, slices };
}

print_info::FileInfo infos(ThumbSource &source, uint32_t us) {
    print_info::FileInfo out;
    Step step;
    while ((step = source.infos(us, out)) == Step::more) {
    }
    REQUIRE(step == Step::done);
    return out;
}

constexpr const char *pen_file = "od3d_stylo_vignettes.gcode"; // vignette de 313 × 173

} // namespace

TEST_CASE("od3d: ThumbSource, three images and the metadata from one opening") {
    slice_step_us = 1;
    Cells source_cells(thumb::width(ThumbSize::home));
    ThumbSource source(4096, source_cells);
    REQUIRE(source.begin(pen_file));
    const auto grid = image(source, ThumbSize::grid, UINT32_MAX);
    const auto home = image(source, ThumbSize::home, UINT32_MAX);
    const auto info = infos(source, UINT32_MAX);
    const auto printing = image(source, ThumbSize::printing, UINT32_MAX);
    CHECK(info.pens == 3);
    CHECK(grid.second == 1);
    CHECK(grid.first.size() > 500);
    CHECK((grid.first.size() < printing.first.size() && printing.first.size() < home.first.size()));

    // Dans un autre ordre, par petites lectures et par tranches d'une ligne : les mêmes octets
    Cells sliced_cells(thumb::width(ThumbSize::home));
    ThumbSource sliced(1024, sliced_cells);
    REQUIRE(sliced.begin(pen_file));
    CHECK(infos(sliced, 0).pens == 3);
    const auto again = image(sliced, ThumbSize::printing, 0);
    CHECK(again.first == printing.first);
    CHECK(again.second == thumb::height(ThumbSize::printing));
    CHECK(image(sliced, ThumbSize::grid, 0).first == grid.first);

    // Une passe abandonnée au milieu ne gêne pas la suivante
    Collected dropped;
    CHECK(sliced.image(ThumbSize::home, 0, dropped) == Step::more);
    CHECK(infos(sliced, UINT32_MAX).pens == 3);
    CHECK(image(sliced, ThumbSize::home, UINT32_MAX).first == home.first);
}

TEST_CASE("od3d: ThumbSource reads a binary G-code") {
    slice_step_us = 1;
    Cells source_cells(thumb::width(ThumbSize::home));
    ThumbSource source(4096, source_cells);
    REQUIRE(source.begin(OD3D_BGCODE)); // PrusaSlicer 2.8.1
    const auto grid = image(source, ThumbSize::grid, UINT32_MAX);
    const auto home = image(source, ThumbSize::home, 3);
    CHECK(home.second > 1);
    const auto info = infos(source, UINT32_MAX);
    CHECK(info.seconds > 0);
    CHECK(info.used == 1);
    CHECK(image(source, ThumbSize::grid, UINT32_MAX).first == grid.first);
}

TEST_CASE("od3d: ThumbSource, no image, no file, a file cut in the middle") {
    slice_step_us = 1;
    Collected out;
    Cells source_cells(thumb::width(ThumbSize::home));
    ThumbSource source(4096, source_cells);
    CHECK_FALSE(source.begin("od3d_missing_file.gcode"));
    CHECK(source.image(ThumbSize::grid, UINT32_MAX, out) == Step::unreadable);

    REQUIRE(source.begin("test_plain.gcode")); // vignettes d'une autre taille
    CHECK(source.image(ThumbSize::grid, UINT32_MAX, out) == Step::no_image);
    CHECK(infos(source, UINT32_MAX).seconds > 0);

    constexpr const char *cut = "od3d_cut.bgcode";
    std::filesystem::copy_file(OD3D_BGCODE, cut, std::filesystem::copy_options::overwrite_existing);
    std::filesystem::resize_file(cut, 5000);
    REQUIRE(source.begin(cut));
    const Step step = source.image(ThumbSize::grid, UINT32_MAX, out);
    CHECK(step != Step::done);
    CHECK(step != Step::more);
    source.close();
    std::filesystem::remove(cut);
}
