#pragma once
namespace freertos {
struct BinarySemaphore { // la demande est déjà finie quand on l'attend
    void acquire() {}
    void release() {}
};
} // namespace freertos
