#pragma once
#include "etat.hpp"
namespace transfers {
struct Monitor {
    static Monitor instance;
    std::optional<int> id() const { return etat.envoi; }
};
inline Monitor Monitor::instance;
} // namespace transfers
