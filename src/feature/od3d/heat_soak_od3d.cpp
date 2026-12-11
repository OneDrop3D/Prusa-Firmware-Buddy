/// @file
#include "heat_soak_od3d.hpp"

#include <atomic>
#include <feature/od3d/store_od3d.hpp>

namespace od3d::heat_soak {

namespace {
    std::atomic<int16_t> cached { -1 }; ///< -1 : pas encore lu
} // namespace

uint8_t off() {
    int16_t bits = cached.load(std::memory_order_relaxed);
    if (bits < 0) {
        // Première lecture : sous le verrou, une seule fois ; une écriture faite entre-temps garde sa valeur
        int16_t expected = -1;
        cached.compare_exchange_strong(expected, int16_t(od3d_store().od3d_heat_soak_off.get()), std::memory_order_relaxed);
        bits = cached.load(std::memory_order_relaxed);
    }
    return uint8_t(bits);
}

void set_off(uint8_t bits) {
    od3d_store().od3d_heat_soak_off.set(bits);
    cached.store(bits, std::memory_order_relaxed);
}

} // namespace od3d::heat_soak
