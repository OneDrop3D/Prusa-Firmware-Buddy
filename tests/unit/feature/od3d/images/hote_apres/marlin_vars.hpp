#pragma once
#include "hote.hpp"
struct MarlinVars {
    bool media_inserted = true;
    struct {
        float get() const { return 0; }
    } max_printed_z;
};
inline MarlinVars &marlin_vars() {
    static MarlinVars v;
    return v;
}
