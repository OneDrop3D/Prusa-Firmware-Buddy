// OneDrop3D (F43) : jamais de départ d'impression dans ces tests, le changement d'outil de Prusa est testé tel quel
#include "../../../../../../src/feature/od3d/filament_memory_od3d.hpp"

namespace od3d::filament_memory {

void on_print_start(bool) {}

bool take_print_start_tool_change() {
    return false;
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
