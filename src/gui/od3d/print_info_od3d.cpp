/// @file
#include "print_info_od3d.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace od3d::print_info {

namespace {

    /// Appelle f(index, élément) pour chaque élément de la liste, espaces de tête retirés
    template <class F>
    void for_each_item(std::string_view list, char separator, F &&f) {
        for (uint8_t i = 0; i < max_tools && !list.empty(); ++i) {
            const size_t end = list.find(separator);
            std::string_view item = list.substr(0, end);
            while (!item.empty() && item.front() == ' ') {
                item.remove_prefix(1);
            }
            f(i, item);
            list = end == std::string_view::npos ? std::string_view {} : list.substr(end + 1);
        }
    }

    float to_float(std::string_view item) {
        char buf[16];
        const size_t n = std::min(item.size(), sizeof(buf) - 1);
        memcpy(buf, item.data(), n);
        buf[n] = '\0';
        return strtof(buf, nullptr);
    }

} // namespace

float FileInfo::total_grams() const {
    float total = 0;
    for (float g : grams) {
        total += g;
    }
    return total;
}

void parse_metadata(FileInfo &info, std::string_view name, std::string_view value) {
    if (name == "estimated printing time (normal mode)") {
        info.seconds = parse_duration(value);
    } else if (name == "filament used [g]") {
        for_each_item(value, ',', [&](uint8_t i, std::string_view item) {
            info.grams[i] = to_float(item);
            if (info.grams[i] > 0.0003f) {
                info.used |= 1 << i;
            }
            info.given = uint8_t(i + 1);
        });
    } else if (name == "filament used [mm]") {
        info.millimeters = 0;
        for_each_item(value, ',', [&](uint8_t, std::string_view item) {
            info.millimeters += to_float(item);
        });
    } else if (name == "temperature") {
        for_each_item(value, ',', [&](uint8_t i, std::string_view item) {
            info.nozzle[i] = int16_t(to_float(item));
        });
    } else if (name == "first_layer_bed_temperature" || name == "bed_temperature") {
        // OneDrop3D (08/12) : pour la ligne du plateau froid ; le M140 du départ prend la valeur du 1er outil
        int16_t &bed = name == "bed_temperature" ? info.bed_other : info.bed_first_layer;
        for_each_item(value, ',', [&](uint8_t i, std::string_view item) {
            if (i == 0) {
                bed = int16_t(to_float(item));
            }
        });
    } else if (name == "filament_type") {
        for_each_item(value, ';', [&](uint8_t i, std::string_view item) {
            const size_t n = std::min(item.size(), info.types[i].size() - 1);
            memcpy(info.types[i].data(), item.data(), n);
            info.types[i][n] = '\0';
        });
    }
}

uint32_t parse_duration(std::string_view text) {
    uint32_t total = 0, number = 0;
    for (char c : text) {
        if (c >= '0' && c <= '9') {
            number = number * 10 + (c - '0');
            continue;
        }
        switch (c) {
        case 'd':
            total += number * 86400;
            break;
        case 'h':
            total += number * 3600;
            break;
        case 'm':
            total += number * 60;
            break;
        case 's':
            total += number;
            break;
        default:
            continue; // espaces : le nombre continue jusqu'à son unité
        }
        number = 0;
    }
    return total;
}

void format_hm(uint32_t seconds, char *buf, size_t size) {
    snprintf(buf, size, "%u h %02u", unsigned(seconds / 3600), unsigned(seconds / 60 % 60));
}

uint8_t wrap_lines(char *s, size_t cols) {
    uint8_t lines = 1;
    size_t width = 0, width_at_space = 0; ///< caractères de la ligne en cours ; avant sa dernière espace
    char *space = nullptr;
    for (char *p = s; *p; ++p) {
        if ((*p & 0xC0) == 0x80) {
            continue; // suite d'un caractère UTF-8
        }
        if (*p == ' ') {
            space = p;
            width_at_space = width;
        }
        if (++width > cols && space) {
            *space = '\0';
            ++lines;
            width -= width_at_space + 1;
            space = nullptr;
        }
    }
    return lines;
}

int corner_inset(int y, int h, int r) {
    const int d = y < r ? r - 1 - y : (y >= h - r ? y - (h - r) : -1);
    if (d < 0) {
        return 0;
    }
    int inside = 0;
    while (inside < r && inside * inside + d * d < r * r) {
        ++inside;
    }
    return r - inside;
}

namespace {
    constexpr int strip_track_top = 4, strip_track_h = 12, strip_track_r = 6;

    int strip_done(int w, int percent) {
        return w * std::min(percent, 100) / 100;
    }

    int strip_cursor(int w, int percent) {
        return std::clamp(strip_done(w, percent) - 1, 0, w - 3);
    }
} // namespace

StripPart strip_part(int x, int y, int w, int h, int percent) {
    // Piste arrondie, partie faite orange, curseur blanc de 3 px
    const int done = strip_done(w, percent);
    const int cursor = strip_cursor(w, percent);
    if (x >= cursor && x < cursor + 3) {
        return (x != cursor + 1 && (y == 0 || y == h - 1)) ? StripPart::outside : StripPart::cursor; // coins de 1 px
    }
    const int ty = y - strip_track_top;
    const int inset = ty >= 0 && ty < strip_track_h ? corner_inset(ty, strip_track_h, strip_track_r) : w;
    if (x < inset || x >= w - inset) {
        return StripPart::outside;
    }
    return x < done - inset ? StripPart::done : StripPart::track;
}

std::pair<int, int> strip_changed(int w, int from, int to) {
    // Ce qui bouge à un pourcentage donné : le bout arrondi de la partie faite (jusqu'au rayon en deçà) et le curseur ;
    // entre deux pourcentages, tout ce qui est entre les deux
    const auto first = [w](int p) { return std::min(strip_cursor(w, p), strip_done(w, p) - strip_track_r); };
    const auto end = [w](int p) { return std::max(strip_cursor(w, p) + 3, strip_done(w, p)); };
    return { std::max(0, std::min(first(from), first(to))), std::min(w, std::max(end(from), end(to))) };
}

CachePlan plan_caches(size_t free, size_t reserve, size_t folder, size_t infos, size_t thumbs_overhead) {
    CachePlan plan;
    const auto take = [&](size_t bytes) {
        if (bytes == 0 || free < bytes + reserve) {
            return false;
        }
        free -= bytes;
        return true;
    };
    plan.folder = take(folder);
    plan.infos = take(infos);
    for (const uint16_t pool : { 16 * 1024, 8 * 1024, 4 * 1024 }) {
        if (thumbs_overhead && take(thumbs_overhead + pool)) {
            plan.thumbs = pool;
            break;
        }
    }
    return plan;
}

} // namespace od3d::print_info
