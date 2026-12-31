/// @file
#include "force_probe_od3d.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdlib>
#include <FreeRTOS.h>
#include <heap.h>
#include <Marlin.h>

namespace od3d::force_probe {

namespace {

    /// 6 Ko pris au tas par reserve() ou start(), rendus par release() à la fin de la mesure (session::Session) : statiques avant,
    /// ils manquaient au réseau (écran bleu « Out of heap memory » du 25/11). L'interruption n'écrit que si armed est
    /// vrai, et release() le remet à faux avant de libérer : elle ne peut pas l'interrompre au milieu d'une écriture.
    std::atomic<force::TracePoint *> buffer = nullptr;

    std::atomic<bool> armed = false;
    std::atomic<uint16_t> count = 0;
    std::atomic<bool> overflow = false;

    // État de l'interruption (écrit par start() seulement quand armed est faux)
    bool have_base = false;
    float base_force = 0;
    float base_x = 0;
    float last_x = 0;
    float sum_force = 0;
    float sum_x = 0;
    bool use_y = false; ///< position le long de Y plutôt que X
    bool keep_e = false; ///< position de l'extrudeur gardée après les points (capacity_with_e)
    float base_e = 0;
    float last_e = 0;
    float sum_e = 0;
    uint8_t summed = 0;
    uint32_t first_us = 0;
    std::atomic<uint32_t> last_us = 0;

    // Fenêtre de mesure : écrite par l'interruption seulement quand window_on est vrai
    std::atomic<bool> window_on = false;
    uint32_t window_count = 0;
    float window_shift = 0; ///< premier point de la fenêtre : sommes des écarts à lui (précision des flottants)
    float window_sum = 0;
    float window_sum_sq = 0;

    int16_t *e_of(force::TracePoint *points) {
        return reinterpret_cast<int16_t *>(points + capacity_with_e);
    }
    static_assert(capacity_with_e * (sizeof(force::TracePoint) + sizeof(int16_t)) <= capacity * sizeof(force::TracePoint));

} // namespace

void on_loadcell_sample(uint32_t time_us, float force_g, float x_mm, float y_mm, float e_mm) {
    if (!armed.load(std::memory_order_acquire)) {
        return;
    }
    if (use_y) {
        x_mm = y_mm; // la trace garde la position le long des lignes
    }
    if (!std::isfinite(force_g)) {
        return;
    }
    force_g = -force_g; // la cellule donne une charge négative quand la buse appuie : force vers le haut positive
    if (std::isfinite(x_mm)) {
        last_x = x_mm;
        last_e = e_mm; // même échantillon de positionLookback
    } else if (!have_base) {
        return; // pas encore de position connue : un zéro de X indéfini fausserait toute la trace
    } else {
        x_mm = last_x; // positionLookback ne connaît pas encore cet instant : dernière position connue
        e_mm = last_e;
    }
    if (!have_base) {
        have_base = true;
        base_force = force_g;
        base_x = x_mm;
        base_e = e_mm;
        first_us = time_us;
    }
    sum_force += force_g;
    sum_x += x_mm;
    sum_e += e_mm - base_e;
    if (++summed < decimation) {
        return;
    }
    const float point_force = sum_force / float(summed) - base_force;
    if (window_on.load(std::memory_order_acquire)) {
        if (window_count == 0) {
            window_shift = point_force;
        }
        const float d = point_force - window_shift;
        window_sum += d;
        window_sum_sq += d * d;
        ++window_count;
    }
    const uint16_t n = count.load(std::memory_order_relaxed);
    force::TracePoint *const points = buffer.load(std::memory_order_relaxed);
    if (points && n < (keep_e ? capacity_with_e : capacity)) {
        if (keep_e) {
            e_of(points)[n] = int16_t(std::clamp(sum_e / float(summed) / force::e_unit_mm, -32767.f, 32767.f));
        }
        points[n] = force::make_point(point_force, sum_x / float(summed) - base_x);
        last_us.store(time_us, std::memory_order_relaxed);
        count.store(n + 1, std::memory_order_release);
    } else {
        overflow.store(true, std::memory_order_relaxed);
    }
    sum_force = 0;
    sum_x = 0;
    sum_e = 0;
    summed = 0;
}

bool reserve() {
    // 8 Ko laissés aux allocations de Prusa, qui n'ont pas de repli (écran rouge) : la mesure automatique tourne pendant une
    // impression, parfois avec Prusa Connect
    constexpr size_t keep = 8 * 1024;
    if (!buffer.load(std::memory_order_relaxed) && xPortGetFreeHeapSize() >= capacity * sizeof(force::TracePoint) + keep) {
        buffer.store(static_cast<force::TracePoint *>(malloc_fallible(capacity * sizeof(force::TracePoint))), std::memory_order_relaxed);
    }
    return buffer.load(std::memory_order_relaxed) != nullptr;
}

bool start(bool along_y, bool with_e) {
    armed.store(false, std::memory_order_release);
    window_on.store(false, std::memory_order_release);
    // L'interruption ne touche plus à son état (armed faux) : on peut le remettre à zéro
    const bool traced = reserve();
    use_y = along_y;
    keep_e = with_e;
    sum_e = 0;
    last_e = 0;
    have_base = false;
    sum_force = 0;
    sum_x = 0;
    summed = 0;
    last_x = NAN;
    count.store(0, std::memory_order_relaxed);
    overflow.store(false, std::memory_order_relaxed);
    armed.store(true, std::memory_order_release); // après buffer : l'interruption le voit avec lui
    return traced;
}

void stop() {
    armed.store(false, std::memory_order_release);
    window_on.store(false, std::memory_order_release);
}

void release() {
    stop();
    count.store(0, std::memory_order_relaxed);
    free(buffer.exchange(nullptr));
}

void window_begin() {
    window_on.store(false, std::memory_order_release);
    // L'interruption ne touche plus aux sommes (window_on faux) : on peut les remettre à zéro
    window_count = 0;
    window_sum = 0;
    window_sum_sq = 0;
    window_on.store(true, std::memory_order_release);
}

void window_end() {
    window_on.store(false, std::memory_order_release);
}

WindowStats window() {
    if (window_on.load(std::memory_order_acquire) || window_count == 0) {
        return {};
    }
    const float n = float(window_count);
    const float mean = window_sum / n;
    const float var = window_sum_sq / n - mean * mean;
    return { .count = window_count, .mean_g = window_shift + mean, .sd_g = std::sqrt(std::max(var, 0.f)) };
}

bool recording() {
    return armed.load(std::memory_order_relaxed);
}

force::Trace trace() {
    force::TracePoint *const points = buffer.load(std::memory_order_relaxed);
    return force::Trace(points, points ? count.load(std::memory_order_acquire) : 0);
}

std::span<const int16_t> extrusion() {
    force::TracePoint *const points = buffer.load(std::memory_order_relaxed);
    return keep_e && points ? std::span<const int16_t>(e_of(points), count.load(std::memory_order_acquire)) : std::span<const int16_t>();
}

float dt() {
    const uint16_t n = count.load(std::memory_order_acquire);
    if (n < 2) {
        return 0;
    }
    // Du premier échantillon au dernier du dernier point : n × decimation − 1 intervalles de la cellule
    const uint32_t span_us = last_us.load(std::memory_order_relaxed) - first_us;
    return float(span_us) * 1e-6f * float(decimation) / float(uint32_t(n) * decimation - 1);
}

bool overflowed() {
    return overflow.load(std::memory_order_relaxed);
}

bool write_csv(FILE *file, float label) {
    if (!file) {
        return false;
    }
    const force::Trace t = trace();
    const auto e = extrusion();
    const float step = dt();
    for (size_t i = 0; i < t.size(); ++i) {
        if (csv_printf(file, "D,%.4f,%.4f,%.2f,%.2f,%.4f\n", double(label), double(float(i) * step), double(force::x_mm(t[i])), double(force::force_g(t[i])),
                double(i < e.size() ? float(e[i]) * force::e_unit_mm : 0.f))
            < 0) {
            return false;
        }
        if (i % 64 == 63) {
            idle(true); // CAL-1 : jusqu'à 1 000 lignes sur une clé lente : régulation et chien de garde servis
        }
    }
    return true;
}

} // namespace od3d::force_probe
