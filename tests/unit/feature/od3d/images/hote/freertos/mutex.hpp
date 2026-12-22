#pragma once
namespace freertos {
struct Mutex {
    void lock() {}
    void unlock() {}
    bool try_lock() { return true; }
};
} // namespace freertos
