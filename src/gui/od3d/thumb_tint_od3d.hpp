/// @file
/// OneDrop3D (28/12, « c'est noir alors que le filament sélectionné est violet ») : la vignette d'un G-code, dessinée par le
/// trancheur avec ses couleurs à lui, aux couleurs des bobines choisies. Pur : tests/unit/feature/od3d/thumb_tint_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <gui/qoi_decoder.hpp>
#include <utils/color.hpp>

namespace od3d {

/// Le trancheur éclaire la pièce : un point vaut couleur × lumière + reflet. On retrouve la lumière et le reflet avec la couleur
/// du fichier, et on refait le point avec celle de la bobine
struct ThumbTint {
    static constexpr uint8_t max_tools = 5;

    struct Tool {
        Color file, spool;
        bool operator==(const Tool &) const = default;
    };
    std::array<Tool, max_tools> tools {};
    uint8_t count = 0; ///< 0 : l'image telle quelle

    bool operator==(const ThumbTint &) const = default;

    void add(Color file, Color spool) {
        if (count < max_tools) {
            tools[count++] = { file, spool };
        }
    }

    qoi::Pixel apply(qoi::Pixel p) const {
        if (!count || !p.a) {
            return p;
        }
        const Rgb at { float(p.r), float(p.g), float(p.b) };
        Light best {};
        const Tool *tool = nullptr;
        for (uint8_t i = 0; i < count; ++i) {
            if (const Light l = light(at, rgb(tools[i].file)); !tool || l.error < best.error) {
                best = l;
                tool = &tools[i];
            }
        }
        if (best.error > max_error || tool->file == tool->spool) {
            return p; // ni l'une ni l'autre des couleurs du fichier : le plateau, un logo
        }
        // Une bobine noire se confondrait avec le fond : un gris très foncé, la forme se voit
        Rgb to = rgb(tool->spool);
        const float lift = std::max(0.f, darkest - std::max({ to[0], to[1], to[2] }));
        const auto shade = [&](uint8_t c) { return uint8_t(std::clamp((to[c] + lift) * best.shade + best.gloss, 0.f, 255.f)); };
        return { shade(0), shade(1), shade(2), p.a };
    }

private:
    using Rgb = std::array<float, 3>;
    static constexpr float max_error = 45.f; ///< écart moyen d'une composante
    static constexpr float darkest = 60.f;
    static constexpr float least_shade = 0.28f; ///< la face la moins éclairée d'une pièce, chez PrusaSlicer

    struct Light {
        float shade = 1, gloss = 0;
        float error = 0;
    };

    static Rgb rgb(Color c) { return { float(c.r), float(c.g), float(c.b) }; }
    static float mean(const Rgb &v) { return (v[0] + v[1] + v[2]) / 3; }

    static Light light(const Rgb &p, const Rgb &file) {
        const auto [low, high] = std::ranges::minmax_element(file);
        const size_t lo = low - file.begin(), hi = high - file.begin();
        const float chroma = *high - *low;
        Light l;
        if (chroma >= 48) {
            l.shade = std::clamp((p[hi] - p[lo]) / chroma, 0.f, 1.2f);
            l.gloss = std::clamp(p[lo] - *low * l.shade, 0.f, 80.f);
        } else if (mean(file) >= 48) { // un gris, un blanc : tout est lumière
            l.shade = std::clamp(mean(p) / mean(file), 0.f, 1.2f);
        } else { // noire : il ne reste que le reflet
            l.gloss = std::clamp(mean(p) - mean(file) / 2, 0.f, 80.f);
            l.shade = 0.5f;
        }
        for (uint8_t c = 0; c < 3; ++c) {
            l.error += std::abs(file[c] * l.shade + l.gloss - p[c]) / 3;
        }
        if (chroma < 48 && mean(file) >= 48 && l.shade < least_shade) {
            l.error += 2 * max_error; // le gris du plateau n'est pas un blanc mal éclairé
        }
        if (mean(file) < 48) {
            l.shade = std::min(0.45f + l.gloss / 60, 1.f);
            l.gloss = 0;
        }
        return l;
    }
};

} // namespace od3d
