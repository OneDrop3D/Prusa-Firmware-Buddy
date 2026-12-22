#pragma once
#include "etat.hpp"
inline uint32_t ticks_ms() { return etat.ms; }
inline uint32_t ticks_us() { // chaque lecture de l'heure en a pris trop : une entrée du dossier par tranche
    static uint32_t us = 0;
    return us += 11000;
}
inline int32_t ticks_diff(uint32_t a, uint32_t b) { return int32_t(a - b); }
