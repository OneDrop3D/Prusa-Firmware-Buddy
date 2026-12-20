/// @file
#include "speed_limits_od3d.hpp"

#include <atomic>
#include <feature/od3d/store_od3d.hpp>
#include <inc/MarlinConfig.h>

namespace od3d::speed_limits {

namespace {
    constexpr float prusa_feedrates[] = DEFAULT_MAX_FEEDRATE;
    constexpr uint32_t prusa_accelerations[] = DEFAULT_MAX_ACCELERATION;
    constexpr float hw_feedrates[] = HWLIMIT_NORMAL_MAX_FEEDRATE;
    constexpr uint32_t hw_accelerations[] = HWLIMIT_NORMAL_MAX_ACCELERATION;
    static_assert(ceiling(Level::prusa).feedrate == prusa_feedrates[0] && ceiling(Level::prusa).acceleration == prusa_accelerations[0]);
    static_assert(ceiling(Level::full).feedrate == hw_feedrates[0] && ceiling(Level::full).acceleration == hw_accelerations[0]);

    std::atomic<int16_t> cached { -1 }; ///< -1 : pas encore lu
} // namespace

Level level() {
    int16_t raw = cached.load(std::memory_order_relaxed);
    if (raw < 0) {
        // Première lecture : une écriture faite entre-temps garde sa valeur
        int16_t expected = -1;
        cached.compare_exchange_strong(expected, int16_t(od3d_store().od3d_speed_limits.get()), std::memory_order_relaxed);
        raw = cached.load(std::memory_order_relaxed);
    }
    return level_of(uint8_t(raw));
}

void set_level(Level l) {
    od3d_store().od3d_speed_limits.set(std::to_underlying(l));
    cached.store(std::to_underlying(l), std::memory_order_relaxed);
}

} // namespace od3d::speed_limits
