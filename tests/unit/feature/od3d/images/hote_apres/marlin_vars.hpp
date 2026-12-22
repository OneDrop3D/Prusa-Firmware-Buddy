#pragma once
#include "hote.hpp"
namespace marlin_server {
enum class State { Idle, PrintPreviewInit, Paused, Printing, Finished, Aborted };
}
struct MarlinVars {
    bool media_inserted = true;
    marlin_server::State print_state = marlin_server::State::Idle;
    struct {
        float get() const { return 0; }
    } max_printed_z;
};
inline MarlinVars &marlin_vars() {
    static MarlinVars v;
    return v;
}
