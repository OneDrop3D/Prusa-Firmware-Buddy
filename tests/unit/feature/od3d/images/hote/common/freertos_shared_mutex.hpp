#pragma once
namespace freertos {
struct SharedMutexProxy {
    explicit SharedMutexProxy(int *) {}
    void lock_shared() {}
    void unlock_shared() {}
    bool try_lock_shared() { return true; }
    void lock() {}
    void unlock() {}
};
} // namespace freertos
