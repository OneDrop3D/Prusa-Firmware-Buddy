#pragma once
#include "etat.hpp"
namespace transfers {
struct ChangedPath {
    static ChangedPath instance;
    uint32_t change_chain_hash(const char *) { return etat.change; }
};
inline ChangedPath ChangedPath::instance;
} // namespace transfers
