// OneDrop3D (F43) : pas de départ d'impression dans ces tests, le changement d'outil de Prusa est testé tel quel ; sauf print_start
#include "../../../../../../src/feature/od3d/filament_memory_od3d.hpp"

#include <utility>

namespace od3d::filament_memory {

void on_print_start(bool) {}

bool print_start = false;
bool take_print_start_tool_change() {
    return std::exchange(print_start, false);
}
int starts_done = 0;
void print_start_tool_change_done() {
    ++starts_done;
}

void start_short_purge() {}
int forgotten_start_purges = 0;
void forget_start_purge() {
    ++forgotten_start_purges;
}

void start_heat_release() {}
void start_heat_wait() {}
int16_t unload_celsius() {
    return 0;
}

} // namespace od3d::filament_memory
