#pragma once
// La machine vue par file_list_od3d.cpp ; le test la règle
#include <cstddef>
#include <cstdint>
#include <optional>
struct Etat {
    bool cle = true, imprime = false;
    std::optional<int> envoi;
    uint32_t change = 1;
    size_t tas = 60 * 1024;
    uint32_t ms = 1000;
};
extern Etat etat;
