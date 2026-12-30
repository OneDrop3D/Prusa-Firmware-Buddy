/// @file
/// OneDrop3D (T288) : maison connectée. Ce que Home Assistant change sur l'imprimante par le réseau (/api/v1/od3d/home, doc/od3d/MAISON.md) :
/// thème, luminosité de l'écran, éclairage de l'enceinte, couleur de la barre. Rien qui chauffe ni qui bouge.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace od3d::home {

inline constexpr int32_t bar_auto = -1; ///< la barre garde ses propres couleurs
inline constexpr int32_t no_theme = -1;
inline constexpr uint8_t min_screen = 10; ///< comme « Luminosité » : l'écran doit rester lisible pour être remonté

/// Couleur demandée pour la barre et le bandeau du plateau (0xRRGGBB, 0 : éteints), ou bar_auto. Pas gardée après un redémarrage
inline std::atomic<int32_t> bar = bar_auto;

/// Thème demandé (valeur du réglage « OD3D Theme »), que l'interface met en place dans son fil ; no_theme : aucun
inline std::atomic<int32_t> wanted_theme = no_theme;

/// Écran à allumer (1) ou à éteindre (0), par le fil de l'interface
inline constexpr int8_t screen_as_is = -1;
inline std::atomic<int8_t> wanted_screen = screen_as_is;

struct Command {
    enum class Key : uint8_t {
        theme,
        screen, ///< %, min_screen à 100
        screen_on, ///< 0 ou 1
        light, ///< 0 à 255
        bar,
    };
    Key key;
    int32_t value;

    bool operator==(const Command &) const = default;
};

/// « theme/3 », « screen/60 », « screen/off », « light/128 », « bar/ff0000 », « bar/auto » ; rien si ce n'est pas exactement cela
constexpr std::optional<Command> parse(std::string_view text) {
    const size_t slash = text.find('/');
    if (slash == text.npos) {
        return std::nullopt;
    }
    const std::string_view key = text.substr(0, slash), value = text.substr(slash + 1);
    const auto number = [&](int base, int32_t min, int32_t max) -> std::optional<int32_t> {
        int32_t v = 0;
        for (const char c : value) {
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                : c >= 'A' && c <= 'F'                                              ? c - 'A' + 10
                                                                                    : base;
            if (digit >= base || (v = v * base + digit) > max) {
                return std::nullopt;
            }
        }
        return value.empty() || v < min ? std::nullopt : std::optional(v);
    };
    using Key = Command::Key;
    const auto made = [](Key k, std::optional<int32_t> v) { return v ? std::optional(Command { k, *v }) : std::nullopt; };
    if (key == "theme") {
        return made(Key::theme, number(10, 0, 255));
    }
    if (key == "screen") {
        if (value == "on" || value == "off") {
            return Command { Key::screen_on, value == "on" };
        }
        return made(Key::screen, number(10, min_screen, 100));
    }
    if (key == "light") {
        return made(Key::light, number(10, 0, 255));
    }
    if (key == "bar") {
        return made(Key::bar, value == "auto" ? std::optional(bar_auto) : value.size() == 6 ? number(16, 0, 0xFFFFFF)
                                                                                            : std::nullopt);
    }
    return std::nullopt;
}

} // namespace od3d::home
