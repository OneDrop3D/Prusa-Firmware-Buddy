/// @file
/// OneDrop3D : les liaisons du moteur par bandes avec le firmware (canvas_od3d.hpp) : polices, icônes de qoi.data,
/// traductions, tas. Le banc d'images (tests/unit/feature/od3d/banc) a les siennes ; ce fichier n'est compilé que
/// pour l'imprimante. Rien d'ici ne s'exécute avant le premier dessin : pas d'objet global, pas de constructeur statique.
#include "canvas_od3d.hpp"

#include "perf_od3d.hpp"

#include <fcntl.h>
#include <fonts.hpp>
#include <FreeRTOS.h>
#include <heap.h>
#include <i18n.h>
#include <transfers/monitor.hpp>
#include <unistd.h>

namespace od3d::ui {

// Les polices de Font::small, normal, big et large (resource_font, fonts.cpp) : les mêmes lettres qu'aujourd'hui
static_assert(style::char_w(style::font_body) == font_regular_9x16.w && style::line_h(style::font_body) == font_regular_9x16.h);
static_assert(style::char_w(style::font_title) == font_bold_11x19.w && style::line_h(style::font_title) == font_bold_11x19.h);
static_assert(style::char_w(style::font_value) == font_bold_13x22.w && style::line_h(style::font_value) == font_bold_13x22.h);
static_assert(style::char_w(style::font_hero) == font_bold_30x53.w && style::line_h(style::font_hero) == font_bold_30x53.h);

const font_data::Font &font(style::FontRole role) {
    switch (role) {
    case style::FontRole::title:
        return font_bold_11x19;
    case style::FontRole::value:
        return font_bold_13x22;
    case style::FontRole::hero:
        return font_bold_30x53;
    default:
        return font_regular_9x16;
    }
}

size_t read_resource(uint32_t offset, std::span<std::byte> out) {
    // Un descripteur à lui, ouvert à la première icône, comme display::draw_img (display_ex.cpp) ; jamais fermé
    static int fd = -1;
    const uint32_t start = perf::cycles();
    if (fd < 0) {
        fd = ::open("/system/res/qoi.data", O_RDONLY);
    }
    const ssize_t n = fd >= 0 && ::lseek(fd, off_t(offset), SEEK_SET) >= 0 ? ::read(fd, out.data(), out.size()) : 0;
    perf::counters.res_cycles += perf::cycles() - start; // OD3D_UI.CSV : res_us, res_reads
    ++perf::counters.res_reads;
    return n > 0 ? size_t(n) : 0;
}

string_view_utf8 translate(const char *msgid) {
    return _(msgid);
}

void *frame_alloc(size_t bytes) {
    // Comme le tampon de l'illustration (theme_od3d.cpp) : un bloc rendu à la fin du dessin garde 16 Ko libres, 32 Ko
    // pendant un transfert réseau (le TLS de Prusa Connect, les envois de PrusaSlicer)
    const size_t keep = transfers::Monitor::instance.id().has_value() ? 32 * 1024 : 16 * 1024;
    return xPortGetFreeHeapSize() >= bytes + keep ? malloc_fallible(bytes) : nullptr;
}

} // namespace od3d::ui
