#pragma once
#include "etat.hpp"
namespace marlin_client {
inline bool is_printing() { return etat.imprime; }
} // namespace marlin_client
