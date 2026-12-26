#pragma once

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <array>
#include <utility>

namespace time_tools {

/**
 * @brief Time format enum.
 * @warning Never change these values. They are stored in config_store.
 */
enum class TimeFormat : uint8_t {
    _12h,
    _24h,
    _cnt,
};

/**
 * @brief Time zone offset in minutes. Adds the amount of minutes in + timezones, removes in -.
 * @warning Never change these values. They are stored in config_store.
 */
enum class TimezoneOffsetMinutes : uint8_t {
    no_offset,
    min30,
    min45,
    _cnt
};

/// Mapping of TimezoneOffsetMinutes -> actual amount of minutes
/// !!! This value has to be negated for <0 timezones
constexpr std::array<int8_t, std::to_underlying(TimezoneOffsetMinutes::_cnt)> timezone_offset_minutes_value = {
    0, 30, 45
};

enum class TimezoneOffsetSummerTime : uint8_t {
    no_summertime, ///< No offset
    summertime, ///< +1 hour
    _cnt
};

/// Calculates total timezone offset.
/// This takes into consideration all timezone configs – timezone, minutes offset, summertime
/// @returns the calculated offset in minutes, to be applied on the UTC standard time
int32_t calculate_total_timezone_offset_minutes();

/// @return current time format
TimeFormat get_time_format();

static constexpr time_t invalid_time = static_cast<time_t>(-1);

/// \returns current time adjusted for the timezone offset
time_t get_local_time();

/**
 * @brief Update time string with current time.
 * @warning Not thread safe. Use only from GUI thread.
 * @return true if time string has changed
 */
bool update_time();

/**
 * @brief Access to printed time string.
 * @warning Not thread safe. Use only from GUI thread.
 * This string is updated by update_time() method.
 * @return string with printed time
 */
const char *get_time();

/// OneDrop3D : « 14:05 » ou « 02:05 PM », comme strftime("%H:%M" / "%I:%M %p") qui coûtait 4 Ko de mémoire avec son printf de newlib
/// @return false si le texte ne tient pas
bool format_hour_minute(char *out, size_t size, const tm &time, bool h24);

} // namespace time_tools
