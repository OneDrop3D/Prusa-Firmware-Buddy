#pragma once
#include "etat.hpp"
struct MarlinVars {
    bool media_inserted;
};
inline MarlinVars marlin_vars() { return { etat.cle }; }
