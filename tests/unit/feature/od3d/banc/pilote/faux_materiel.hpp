/// @file
/// OneDrop3D : ce que le pilote de l'écran (src/guiapi/src/ili9488.cpp) demande au matériel, pour le compiler tel quel sur
/// l'hôte ; les octets envoyés vont à un faux écran ILI9488 (carreaux_test.cpp). Les autres en-têtes de ce dossier mènent ici.
#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <bsod/bsod.h>
#undef debug_assert
#define debug_assert(cond) assert(cond) // une erreur du test, pas une promesse au compilateur

#define HAS_TOUCH()  0
#define BOARD_IS_BUDDY() 0
#define LOG_COMPONENT_REF(name) static_assert(true)

namespace option {
inline constexpr bool bootloader = false;
}

// ---- Bus ----
struct SPI_HandleTypeDef {};
enum HAL_StatusTypeDef { HAL_OK, HAL_ERROR };
inline constexpr uint32_t HAL_MAX_DELAY = UINT32_MAX;
enum { SPI_BAUDRATEPRESCALER_4, SPI_BAUDRATEPRESCALER_8, SPI_BAUDRATEPRESCALER_16 };
inline SPI_HandleTypeDef *const spi_handle_lcd = nullptr;
struct SPIBaudRatePrescalerGuard {
    SPIBaudRatePrescalerGuard(SPI_HandleTypeDef *, uint32_t, bool = true) {}
};
HAL_StatusTypeDef HAL_SPI_Transmit(SPI_HandleTypeDef *, uint8_t *data, uint16_t size, uint32_t);
HAL_StatusTypeDef HAL_SPI_Transmit_DMA(SPI_HandleTypeDef *, uint8_t *data, uint16_t size);
HAL_StatusTypeDef HAL_SPI_Receive(SPI_HandleTypeDef *, uint8_t *data, uint16_t size, uint32_t);
HAL_StatusTypeDef HAL_SPI_TransmitReceive(SPI_HandleTypeDef *, uint8_t *out, uint8_t *in, uint16_t size, uint32_t);
HAL_StatusTypeDef HAL_SPI_Abort(SPI_HandleTypeDef *);
inline bool can_be_used_by_dma(const void *) { return true; }

// ---- Fils et temps ----
using osThreadId = int;
inline constexpr uint32_t osWaitForever = UINT32_MAX;
inline osThreadId osThreadGetId() { return 1; }
inline void osDelay(uint32_t) {}
void osSignalSet(osThreadId, int32_t);
void osSignalWait(int32_t, uint32_t);
inline bool sys_is_interrupt() { return false; }
template <int>
void delay_us_precise() {}
struct FauxSysTick {
    uint32_t CTRL = 0;
};
inline FauxSysTick *const SysTick = nullptr;

// ---- Broches et réglages ----
namespace buddy::hw {
struct Pin {
    enum class State { low, high };
};
struct FauxPin {
    Pin::State state = Pin::State::low;
    void write(Pin::State s) { state = s; }
};
inline FauxPin displayCs, displayRs, displayRst;
struct Configuration {
    static Configuration &Instance() {
        static Configuration c;
        return c;
    }
    bool has_display_backlight_control() const { return true; }
};
} // namespace buddy::hw

struct FauxReglages {
    struct Oui {
        bool get() const { return true; }
    } fast_draw_enabled;
    struct Non {
        bool get() const { return false; }
    } reduce_display_baudrate;
};
inline FauxReglages &config_store() {
    static FauxReglages r;
    return r;
}
