/// @file
#include "damping_math_od3d.hpp"

#include <algorithm>
#include <cmath>

namespace od3d::damping {

Resonance analyse(std::span<const float> psd, float start_hz, float step_hz) {
    Resonance r;
    const size_t n = psd.size();
    if (n < 3 || !(step_hz > 0.f)) {
        return r;
    }
    size_t top = 0;
    for (size_t i = 0; i < n; ++i) {
        if (!std::isfinite(psd[i])) {
            return r; // mesure incomplète
        }
        if (psd[i] > psd[top]) {
            top = i;
        }
    }
    if (top == 0 || top + 1 == n || !(psd[top] > 0.f)) {
        return r; // sommet au bord : le pic dépasse le balayage
    }

    const float left = psd[top - 1], centre = psd[top], right = psd[top + 1];
    const float offset = parabolic_offset(left, centre, right);
    const float half = 0.5f * (centre - 0.25f * (left - right) * offset); // moitié du sommet de la parabole

    // Coupure de gauche : dernier point sous la moitié avant le sommet, interpolée avec le suivant
    size_t j = top;
    while (j > 0 && psd[j - 1] >= half) {
        --j;
    }
    if (j == 0) {
        return r;
    }
    const float f_left = start_hz + step_hz * (float(j - 1) + (half - psd[j - 1]) / (psd[j] - psd[j - 1]));

    size_t k = top;
    while (k + 1 < n && psd[k + 1] >= half) {
        ++k;
    }
    if (k + 1 == n) {
        return r;
    }
    const float f_right = start_hz + step_hz * (float(k) + (psd[k] - half) / (psd[k] - psd[k + 1]));

    r.frequency = start_hz + step_hz * (float(top) + offset);
    r.width = f_right - f_left;
    if (!(r.width > 0.f) || !(r.frequency > 0.f)) {
        return r;
    }
    r.q = r.frequency / r.width;
    r.zeta = 0.5f / r.q;
    r.found = true;
    return r;
}

float parabolic_offset(float left, float centre, float right) {
    const float denominator = left - 2.f * centre + right;
    if (!(denominator < 0.f)) {
        return 0.f; // pas un sommet (droite ou creux)
    }
    const float offset = 0.5f * (left - right) / denominator;
    return std::clamp(offset, -0.5f, 0.5f);
}

int16_t curve_height(std::span<const float> values, size_t valid, int x, int w, int h, float scale) {
    valid = std::min(valid, values.size());
    if (valid == 0 || w <= 0 || h <= 0 || x < 0 || x >= w) {
        return -1;
    }
    const size_t n = values.size();
    // Colonne x → position dans les points (0 à n - 1), les deux bords du tracé sur le premier et le dernier point
    const float pos = n > 1 && w > 1 ? float(x) * float(n - 1) / float(w - 1) : 0.f;
    if (pos > float(valid - 1) + 1e-4f) {
        return -1;
    }
    const size_t i = std::min(size_t(pos), valid - 1);
    const float frac = pos - float(i);
    const float a = values[i];
    const float b = i + 1 < valid ? values[i + 1] : a;
    float v = a + (b - a) * frac;
    if (!std::isfinite(v) || !(scale > 0.f)) {
        v = 0.f;
    }
    const float t = std::clamp(v / (scale > 0.f ? scale : 1.f), 0.f, 1.f);
    return int16_t(std::lround(t * float(h - 1)));
}

} // namespace od3d::damping
