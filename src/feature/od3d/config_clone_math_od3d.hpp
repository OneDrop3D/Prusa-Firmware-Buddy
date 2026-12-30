/// @file
/// OneDrop3D (30/12, « on calque correctement une imprimante en exportant la configuration ») : le fichier de réglages, partie
/// pure (tests/unit/feature/od3d/config_clone_test.cpp). Du texte : une ligne d'en-tête avec le modèle, une ligne par valeur
/// (« P 1a2b=00ff » : réglage de Prusa, « O … » : le nôtre), puis la somme de contrôle de tout ce qui précède.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>

namespace od3d::config_clone {

inline constexpr const char *path = "/usb/OD3D_CONFIG.TXT";
inline constexpr std::string_view head = "OD3D CONFIG 1 ";
inline constexpr std::string_view tail = "END ";

/// Une valeur : 128 octets au plus (journal::Backend::MAX_ITEM_SIZE est plus grand, aucun réglage exporté ne l'atteint)
inline constexpr size_t max_value = 128;
inline constexpr size_t line_size = 2 + 4 + 1 + 2 * max_value + 2;

struct Line {
    char store; ///< 'P' ou 'O'
    uint16_t id;
    uint8_t size;
    std::byte value[max_value];
};

/// Longueur écrite, fin de ligne comprise ; 0 : ne tient pas
inline size_t write(std::span<char> out, char store, uint16_t id, std::span<const std::byte> value) {
    if (value.empty() || value.size() > max_value || out.size() < line_size) {
        return 0;
    }
    size_t n = size_t(snprintf(out.data(), out.size(), "%c %04x=", store, unsigned(id)));
    constexpr char digits[] = "0123456789abcdef";
    for (const std::byte b : value) {
        out[n++] = digits[uint8_t(b) >> 4];
        out[n++] = digits[uint8_t(b) & 15];
    }
    out[n++] = '\n';
    out[n] = '\0';
    return n;
}

constexpr int digit(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/// text : sans sa fin de ligne
constexpr std::optional<Line> read(std::string_view text) {
    if (text.size() < 9 || text.size() % 2 == 0 || (text[0] != 'P' && text[0] != 'O') || text[1] != ' ' || text[6] != '=' || (text.size() - 7) / 2 > max_value) {
        return std::nullopt;
    }
    Line l { text[0], 0, uint8_t((text.size() - 7) / 2), {} };
    for (size_t i = 2; i < 6; ++i) {
        const int d = digit(text[i]);
        if (d < 0) {
            return std::nullopt;
        }
        l.id = uint16_t(l.id << 4 | d);
    }
    for (size_t i = 0; i < l.size; ++i) {
        const int high = digit(text[7 + 2 * i]), low = digit(text[8 + 2 * i]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        l.value[i] = std::byte(high << 4 | low);
    }
    return l;
}

} // namespace od3d::config_clone
