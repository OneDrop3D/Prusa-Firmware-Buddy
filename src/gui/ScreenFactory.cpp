#include "ScreenFactory.hpp"
#include "i18n.h"

alignas(std::max_align_t) ScreenFactory::Storage ScreenFactory::storage;

bool ScreenFactory::Creator::is_screen(Func screen) const {
    return *this == Creator(screen);
}
