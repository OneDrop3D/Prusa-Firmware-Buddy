/// @file
/// OneDrop3D (S2, 17/12) : journal des sauts de l'extrudeur pendant l'impression, pour /usb/OD3D_PLAN.CSV. On lit le
/// détecteur de filament coincé de Prusa (e-stall_detector) ; rien n'est corrigé, rien n'est commandé. Prusa n'alerte
/// qu'après plusieurs sauts rapprochés ; un saut isolé, signe possible d'une buse qui se bouche, ne laissait pas de trace.
/// Un saut : le front de la force (filtre de Prusa) passe au-dessus du seuil de Prusa ; compté une fois jusqu'à ce qu'il
/// redescende. Seulement quand l'extrudeur pousse et que rien ne bloque la détection (changement d'outil, G28, G29, M600).
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>

namespace od3d::e_skips {

class Journal {
public:
    /// Là où arrivent les échantillons de la cellule (interruption) : le front filtré, et s'il dépasse le seuil
    void sample(float front, bool over) {
        if (front > recent_peak.load(std::memory_order_relaxed)) {
            recent_peak.store(front, std::memory_order_relaxed);
        }
        if (over && !was_over) {
            recent.fetch_add(1, std::memory_order_relaxed);
        }
        was_over = over;
    }

    /// Fil de Marlin, à chaque tour d'idle() : compte ce qui vient d'arriver si l'extrudeur poussait, l'oublie sinon
    void evaluate(bool pushing) {
        const uint32_t n = recent.exchange(0, std::memory_order_relaxed);
        const float peak = recent_peak.exchange(0.f, std::memory_order_relaxed);
        if (pushing) {
            skips += n;
            highest = std::max(highest, peak);
        }
    }

    /// Fil de Marlin, au départ de l'impression
    void reset() {
        skips = 0;
        highest = 0.f;
    }

    /// Fil de Marlin
    uint32_t count() const { return skips; }
    /// Le plus fort front, saut ou non, dans l'unité du seuil de Prusa (700 000)
    float highest_front() const { return highest; }

private:
    std::atomic<uint32_t> recent = 0;
    std::atomic<float> recent_peak = 0.f;
    bool was_over = false;
    uint32_t skips = 0;
    float highest = 0.f;
};

inline constinit Journal journal;

} // namespace od3d::e_skips
