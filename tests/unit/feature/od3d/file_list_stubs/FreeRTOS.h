#pragma once
#include "etat.hpp"
inline size_t xPortGetFreeHeapSize() { return etat.tas; }
