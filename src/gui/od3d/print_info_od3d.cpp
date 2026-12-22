/// @file
#include "print_info_od3d.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>

namespace od3d::print_info {

namespace {

    /// Appelle f(index, élément) pour chaque élément de la liste, sans les espaces autour ; s'arrête au premier élément
    /// vide, comme GCodeInfo::iterate_items : l'écran et le départ lisent la même chose
    template <class F>
    void for_each_item(std::string_view list, char separator, F &&f) {
        for (uint8_t i = 0; i < max_tools && !list.empty(); ++i) {
            const size_t end = list.find(separator);
            std::string_view item = list.substr(0, end);
            while (!item.empty() && item.front() == ' ') {
                item.remove_prefix(1);
            }
            while (!item.empty() && item.back() == ' ') {
                item.remove_suffix(1);
            }
            if (item.empty()) {
                return;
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

    /// 0 si le fichier écrit n'importe quoi (nan, 1e30)
    int16_t to_temperature(std::string_view item) {
        const float t = to_float(item);
        return t > 0 && t < 1000 ? int16_t(t) : 0;
    }

} // namespace

float FileInfo::total_grams() const {
    float total = 0;
    for (float g : grams) {
        total += g;
    }
    return total;
}

int16_t FileInfo::bed() const {
    const preset_priority::FileTemps &t = temps[used ? std::countr_zero(used) : 0];
    return t.first_bed ? t.first_bed : t.bed;
}

spool_assign::Tool FileInfo::tool(uint8_t tool) const {
    return is_used(tool) ? spool_assign::Tool { .material = types[tool].data(), .need_g = spool_assign::need(grams[tool]), .family = colours[tool] ? spool_assign::family_of(*colours[tool]) : spool_assign::Family::unknown } : spool_assign::Tool {};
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
    } else if (const auto field = preset_priority::temp_field(name)) {
        for_each_item(value, ',', [&](uint8_t i, std::string_view item) {
            info.temps[i].*field = to_temperature(item);
        });
    } else if (name == "stylos") {
        const float n = to_float(value);
        info.pens = n >= 1 && n <= 8 ? uint8_t(n) : 0;
    } else if (name == "filament_type") {
        for_each_item(value, ';', [&](uint8_t i, std::string_view item) {
            const size_t n = std::min(item.size(), info.types[i].size() - 1);
            memcpy(info.types[i].data(), item.data(), n);
            info.types[i][n] = '\0';
        });
    } else if (name == "extruder_colour") {
        for_each_item(value, ';', [&](uint8_t i, std::string_view item) {
            info.colours[i] = spool_assign::file_colour(i, Color::from_string(item));
        });
    }
}

bool parse_pen(std::string_view name, std::string_view value, Pen &out) {
    constexpr std::string_view prefix = "stylo_";
    if (name.size() != prefix.size() + 1 || !name.starts_with(prefix) || name.back() < '1' || name.back() > '8') {
        return false;
    }
    const auto trim = [](std::string_view v) {
        while (!v.empty() && v.front() == ' ') {
            v.remove_prefix(1);
        }
        while (!v.empty() && v.back() == ' ') {
            v.remove_suffix(1);
        }
        return v;
    };
    const size_t end = value.find(';');
    out = { .index = uint8_t(name.back() - '1'), .name = trim(value.substr(0, end)) };
    if (end != std::string_view::npos) {
        const std::string_view rgb = trim(value.substr(end + 1, value.find(';', end + 1) - end - 1));
        out.has_colour = rgb.size() == 6 && std::all_of(rgb.begin(), rgb.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); });
        if (out.has_colour) {
            char hex[7] {};
            memcpy(hex, rgb.data(), 6);
            out.rgb = uint32_t(strtoul(hex, nullptr, 16));
        }
    }
    return true;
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
    if (seconds < 3600) {
        snprintf(buf, size, "%u min", unsigned(seconds / 60)); // pas « 0 h 25 »
    } else {
        snprintf(buf, size, "%u h %02u", unsigned(seconds / 3600), unsigned(seconds / 60 % 60));
    }
}

void format_grams(float grams, char *buf, size_t size) {
    const long g = std::lround(grams);
    if (g >= 1000 && g % 1000 == 0) {
        snprintf(buf, size, "%ld kg", g / 1000);
    } else if (g == 0 && grams > 0.0003f) { // utilisé, mais moins de 0,5 g : pas « 0 g » (H13-4)
        snprintf(buf, size, "< 1 g");
    } else {
        snprintf(buf, size, "%ld g", g);
    }
}

namespace {

    /// « 2h14m », « 9m », « 1d2h3m » (temps écrit par PrusaSlicer dans le nom)
    bool is_duration(std::string_view text) {
        bool digit = false, unit = false;
        for (const char c : text) {
            if (c >= '0' && c <= '9') {
                digit = true;
            } else if (digit && std::string_view("dhms").contains(c)) {
                digit = false;
                unit = true;
            } else {
                return false;
            }
        }
        return unit && !digit;
    }

    /// « 0.2mm » (unit "mm"), « 0.4n » (unit "n") : sous 1 mm, pour ne pas prendre « Cube_20mm »
    bool is_size(std::string_view text, std::string_view unit) {
        if (!text.starts_with("0.") || !text.ends_with(unit)) {
            return false;
        }
        const size_t end = text.size() - unit.size();
        for (size_t i = 2; i < end; ++i) {
            if (text[i] < '0' || text[i] > '9') {
                return false;
            }
        }
        return end == 3 || end == 4;
    }

    /// « PLA », « petg », « PLA-CF », « PA11 », « PLA,PETG » ; pas « PLAQUE »
    bool is_material(std::string_view text) {
        for (const std::string_view m : { "PLA", "PETG", "PCTG", "PET", "ASA", "ABS", "PC", "PA", "TPU", "FLEX", "PVB", "PVA", "PP", "HIPS", "CPE", "BVOH" }) {
            if (text.size() >= m.size() && strncasecmp(text.data(), m.data(), m.size()) == 0 && (text.size() == m.size() || !std::isalpha(static_cast<unsigned char>(text[m.size()])))) {
                return true;
            }
        }
        return false;
    }

    struct NameParts {
        std::string_view part; ///< le nom de la pièce, tel qu'écrit
        std::string_view layer; ///< « 0.2mm », ou vide
    };

    /// Le nom de PrusaSlicer, lu par la fin : « pièce[_0.4n][_0.2mm][_PLA][_COREONE][_2h14m] ». Une fin qu'on ne reconnaît
    /// pas (« _v2 », « (1) ») reste entière. Un nom de machine quelconque n'est pris qu'entre la matière et la durée
    NameParts split_name(std::string_view name) {
        std::string_view rest = name, layer;
        const auto last = [&] {
            const size_t at = rest.rfind('_');
            return at == rest.npos || at == 0 ? std::string_view {} : rest.substr(at + 1);
        };
        const auto drop = [&] { rest = rest.substr(0, rest.rfind('_')); };

        const bool timed = is_duration(last());
        if (timed) {
            drop();
        }
        bool machine = false;
        if (const std::string_view m = last(); !is_material(m) && !is_size(m, "mm") && (timed || m.starts_with("COREONE") || m.starts_with("MK") || m.starts_with("XL") || m.starts_with("MINI"))) {
            const std::string_view before = rest;
            drop();
            machine = is_material(last());
            rest = machine ? rest : before;
        }
        const bool material = is_material(last());
        if (material) {
            drop();
        }
        if (is_size(last(), "mm")) {
            layer = last();
            drop();
            if (is_size(last(), "n")) {
                drop();
            }
        }
        // Une matière ou une durée seule peut être le nom de la pièce (« Support_PLA », « Vis_20m »)
        return !layer.empty() || (material && (timed || machine)) ? NameParts { rest, layer } : NameParts { name, {} };
    }

    std::string_view without_extension(const char *name) {
        const char *ext = strrchr(name, '.');
        return ext && ext != name ? std::string_view(name, ext - name) : std::string_view(name);
    }

    bool starts_character(char c) {
        return (c & 0xC0) != 0x80; // pas la suite d'un caractère sur plusieurs octets
    }

} // namespace

void layer_height(const char *name, std::span<char> out) {
    const std::string_view layer = split_name(without_extension(name)).layer;
    out[0] = '\0';
    if (!layer.empty()) {
        snprintf(out.data(), out.size(), "%.*s mm", int(layer.size()) - 2, layer.data());
    }
}

void part_name(const char *name, bool folder, bool whole, std::span<char> out, size_t n) {
    const std::string_view full = folder ? std::string_view(name) : without_extension(name);
    const std::string_view part = folder || whole ? full : split_name(full).part;
    std::array<char, 128> text; // un nom plus long y perd sa fin
    size_t len = 0, chars = 0;
    for (const char c : part) {
        const char shown = c == '_' ? ' ' : c;
        if (shown == ' ' && (len == 0 || text[len - 1] == ' ')) {
            continue;
        }
        if (len == text.size()) {
            break;
        }
        text[len++] = shown;
        chars += starts_character(c);
    }
    while (len && text[len - 1] == ' ') {
        --len;
        --chars;
    }
    const std::string_view shown(text.data(), len);
    if (chars <= n && len < out.size()) {
        out[shown.copy(out.data(), len)] = '\0';
        return;
    }
    // Le dernier mot distingue souvent deux pièces (« gauche », « droite », « 2 ») : gardé s'il est court
    const size_t space = shown.rfind(' ');
    std::string_view tail = space == shown.npos ? std::string_view {} : shown.substr(space);
    size_t tail_chars = std::count_if(tail.begin(), tail.end(), starts_character);
    if (tail_chars > n / 3 + 1) {
        tail = {};
        tail_chars = 0;
    }
    size_t end = 0;
    for (size_t i = 0, taken = 0; i < len; ++i) {
        if (starts_character(text[i])) {
            if (taken + 3 + tail_chars >= n || i + 3 + tail.size() + 4 >= out.size()) {
                break;
            }
            ++taken;
        }
        end = i + 1;
    }
    while (end && text[end - 1] == ' ') {
        --end;
    }
    snprintf(out.data(), out.size(), "%.*s...%.*s", int(end), text.data(), int(tail.size()), tail.data());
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
