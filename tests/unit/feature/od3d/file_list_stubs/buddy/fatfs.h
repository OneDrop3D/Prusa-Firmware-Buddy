#pragma once
#include <cstdint>
struct FATFS {
    uint8_t fs_type;
    uint16_t id;
};
extern FATFS USBHFatFS;
