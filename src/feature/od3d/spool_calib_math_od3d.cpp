/// @file
#include "spool_calib_math_od3d.hpp"

#include <algorithm>
#include <cmath>

namespace od3d::calib {

// ---- F6 ----

MinTemp find_min_temperature(std::span<const StepPoint> pts, float floor, const MinTempThresholds &th) {
    MinTemp m;
    const size_t count = pts.size();
    m.index = uint8_t(std::min<size_t>(count, 255));
    if (count < 2) {
        m.fit = MinTempFit::too_few_points;
        return m;
    }
    const float f0 = pts[0].force_g;
    if (!std::isfinite(f0) || !(std::fabs(f0) >= th.min_force_g)) {
        m.fit = MinTempFit::weak_signal;
        return m;
    }
    m.sign = f0 < 0 ? -1.f : 1.f;
    m.reference_g = std::fabs(f0);
    for (size_t i = 1; i < count; ++i) {
        const float f = m.sign * pts[i].force_g;
        if (f < th.min_ratio * m.reference_g) { // bobine finie ou filament grignoté (audit du 22/12, n° 41)
            m.fit = MinTempFit::weak_signal;
            m.index = uint8_t(i);
            return m;
        }
        const bool too_hard = !std::isfinite(f) || f > th.max_ratio * m.reference_g;
        const bool too_noisy = pts[i].noise_g > th.max_noise * std::max(f, m.reference_g);
        if (too_hard || too_noisy) {
            m.fit = MinTempFit::found;
            m.temperature = pts[i - 1].x;
            m.index = uint8_t(i);
            return m;
        }
    }
    m.temperature = pts[count - 1].x;
    m.fit = pts[count - 1].x <= floor + 0.5f ? MinTempFit::floor_reached : MinTempFit::not_reached;
    return m;
}

size_t temperature_steps(int16_t start, int16_t floor, int16_t step, std::span<int16_t> out) {
    size_t n = 0;
    if (step <= 0 || start <= floor) {
        return 0;
    }
    for (int t = start; t > floor && n < out.size(); t -= step) {
        out[n++] = int16_t(t);
    }
    if (n < out.size()) {
        out[n++] = floor;
    }
    return n;
}

} // namespace od3d::calib
