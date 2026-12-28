/// @file
#include "spool_assign_math_od3d.hpp"

#include <feature/od3d/filament_memory_math_od3d.hpp>

#include <algorithm>
#include <cmath>
#include <compare>
#include <iterator>

namespace od3d::spool_assign {

namespace {

    struct Mark {
        Family family;
        uint32_t rgb;
    };

    // Couleurs de repère : une couleur est de la famille du repère le plus proche (Color::perceptual_distance). Les 9
    // teintes de nos bobines (spool::tint) y sont
    constexpr Mark marks[] = {
        { Family::black, 0x000000 }, { Family::black, 0x2A2A33 }, { Family::black, 0x3A3A3A }, //
        { Family::white, 0xFFFFFF }, { Family::white, 0xEDEDED }, { Family::white, 0xF5F0DC }, //
        { Family::grey, 0x8A8F96 }, { Family::grey, 0x606468 }, { Family::grey, 0xB8BCC0 }, //
        { Family::red, 0xFF0000 }, { Family::red, 0xD7263D }, { Family::red, 0x8B0000 }, { Family::red, 0xFF4F4F }, //
        { Family::orange, 0xF8651B }, { Family::orange, 0xFF9400 }, //
        { Family::yellow, 0xFFFF00 }, { Family::yellow, 0xF2C14E }, { Family::yellow, 0xD4AF37 }, { Family::yellow, 0xFBEB7D }, //
        { Family::green, 0x00FF00 }, { Family::green, 0x2E9E5B }, { Family::green, 0x006000 }, { Family::green, 0x90D070 }, { Family::green, 0x80F0C0 }, { Family::green, 0x008080 }, { Family::green, 0x808000 }, //
        { Family::blue, 0x0000FF }, { Family::blue, 0x2F6FD6 }, { Family::blue, 0x000080 }, { Family::blue, 0x3EC0FF }, { Family::blue, 0x90C8F0 }, { Family::blue, 0x00FFFF }, //
        { Family::violet, 0x8E44C9 }, { Family::violet, 0xFF00FF }, { Family::violet, 0x800080 }, { Family::violet, 0xB090E0 }, //
        { Family::pink, 0xFF80C0 }, { Family::pink, 0xDB5182 }, { Family::pink, 0xFFC0CB }, { Family::pink, 0xFF007F }, //
        { Family::brown, 0x804000 }, { Family::brown, 0x5C4033 }, { Family::brown, 0xB87F6A }, //
    };

    /// Couleurs que les profils de PrusaSlicer donnent aux outils 1 à 5 (lu dans des fichiers de la 3.0.0-alpha15 et dans
    /// celui des tests de Prusa)
    constexpr uint32_t profile_colours[slots] = { 0xFF8000, 0xDB5182, 0x3EC0FF, 0xFF4F4F, 0xFBEB7D };

    /// Le moins bon d'abord : comparé champ par champ, le plus petit gagne. Des entiers : la somme des mêmes restes dans
    /// un autre ordre est la même
    struct Score {
        uint8_t wrong = 0; ///< bobines d'une autre matière ou d'une autre couleur
        uint8_t short_count = 0; ///< restes connus, trop courts
        uint8_t unknown_count = 0; ///< restes inconnus
        int32_t short_g = 0; ///< moins la somme des restes trop courts : les plus gros d'abord
        int32_t enough_g = 0; ///< somme des restes qui suffisent : les plus entamés d'abord
        uint8_t moves = 0; ///< outils ailleurs que sur leur emplacement direct
        bool nozzle_unused = true; ///< la bobine dans la buse ne sert pas

        auto operator<=>(const Score &) const = default;
    };

    bool has(uint8_t bits, uint8_t slot) {
        return bits & (1 << slot);
    }

} // namespace

Family family_of(Color color) {
    return std::ranges::min_element(marks, {}, [color](const Mark &m) { return Color::perceptual_distance(color, Color::from_raw(m.rgb)); })->family;
}

std::optional<Color> file_colour(uint8_t tool, std::optional<Color> color) {
    return color && tool < slots && color->raw == profile_colours[tool] ? std::nullopt : color;
}

Color drawn_colour(uint8_t tool, std::optional<Color> asked) {
    return asked.value_or(Color::from_raw(profile_colours[tool % slots]));
}

Family file_family(uint8_t tool, std::optional<Color> color) {
    const std::optional<Color> asked = file_colour(tool, color);
    return asked ? family_of(*asked) : Family::unknown;
}

uint16_t need(float grams) {
    return uint16_t(std::clamp(std::ceil(grams * 1.1f), 1.f, 30'000.f));
}

/// Pas en ligne : ses tableaux ne restent pas sur la pile de Marlin pendant la lecture des bobines (slots_for)
[[gnu::noinline]] Order assign(const Tools &tools, const Spools &spools, const Order &direct, uint8_t in_nozzle) {
    // Par outil, un bit par emplacement : là où il peut aller, là où la bobine est la bonne
    Order allowed, right;
    for (uint8_t g = 0; g < slots; ++g) {
        const Tool &tool = tools[g];
        const Spool &own = spools[direct[g]];
        const bool fits = filament_memory::material_fits(tool.material, own.material.data());
        // Le fichier ne dit pas la matière : celle de la bobine du trancheur (fits est vrai pour toutes)
        const std::string_view material = filament_memory::material_fits(tool.material, "") ? own.material.data() : tool.material;
        const Family family = tool.family != Family::unknown ? tool.family : (fits ? own.family : Family::unknown);
        allowed[g] = right[g] = 0;
        for (uint8_t s = 0; s < slots; ++s) {
            const bool same = !material.empty() && material == spools[s].material.data() && family != Family::unknown && family == spools[s].family;
            const bool own_slot = s == direct[g];
            allowed[g] |= uint8_t((same || own_slot || !tool.need_g) << s);
            right[g] |= uint8_t((same || (own_slot && fits && family == Family::unknown)) << s);
        }
    }

    Order best = direct;
    std::optional<Score> best_score;
    Order order = slicer_order;
    do {
        Score score;
        bool ok = true;
        for (uint8_t g = 0; g < slots && ok; ++g) {
            const uint8_t s = order[g];
            ok = has(allowed[g], s);
            score.moves += s != direct[g];
            if (!tools[g].need_g) {
                continue;
            }
            score.wrong += !has(right[g], s);
            score.nozzle_unused = score.nozzle_unused && s != in_nozzle;
            const int16_t left = spools[s].left_g;
            if (left < 0) {
                ++score.unknown_count;
            } else if (left < tools[g].need_g) {
                ++score.short_count;
                score.short_g -= left;
            } else {
                score.enough_g += left;
            }
        }
        if (ok && (!best_score || score < *best_score)) {
            best = order;
            best_score = score;
        }
    } while (std::ranges::next_permutation(order).found);
    return best;
}

bool wrong_colour(const Tool &tool, const Spool &spool) {
    return tool.need_g && filament_memory::material_fits(tool.material, spool.material.data())
        && tool.family != Family::unknown && spool.family != Family::unknown && tool.family != spool.family;
}

} // namespace od3d::spool_assign
