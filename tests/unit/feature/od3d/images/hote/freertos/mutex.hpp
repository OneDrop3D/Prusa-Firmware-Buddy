#pragma once
namespace banc {
extern int verrous_pris; ///< verrous tenus maintenant (FatFs, LittleFS, réseau) : 0 entre deux gestes
}
namespace freertos {
/// Un seul fil : repris sans avoir été rendu, la carte se figerait
struct Mutex {
    bool pris = false;
    void lock(); // hote.cpp
    void unlock() {
        pris = false;
        --banc::verrous_pris;
    }
    bool try_lock() { return pris ? false : (lock(), true); }
};
} // namespace freertos
