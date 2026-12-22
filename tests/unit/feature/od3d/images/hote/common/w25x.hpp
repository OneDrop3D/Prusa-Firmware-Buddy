#pragma once
#include <cstdint>
/// Mémoire externe en RAM : mêmes tailles que la carte (8 Mo, blocs de 4 Ko, LittleFS à 67 blocs du début)
class W25xFlash {
public:
    static constexpr uint32_t block_size = 4096;
    static constexpr uint32_t prog_size = 1;
    static constexpr uint32_t fs_start_address = 67 * block_size;
    static W25xFlash &instance();
    void read(uint32_t addr, uint8_t *data, uint32_t len);
    void program(uint32_t addr, const uint8_t *data, uint32_t len);
    void erase_block(uint32_t addr);
    int fetch_error() { return 0; }
    unsigned long erase_block_size() const { return block_size; }
    uint32_t block_count() const { return 2048; }
};
