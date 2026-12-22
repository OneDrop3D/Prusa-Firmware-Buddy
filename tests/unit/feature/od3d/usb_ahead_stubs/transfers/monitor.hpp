#pragma once
#include <optional>
namespace transfers {
struct Monitor {
    std::optional<int> current;
    std::optional<int> id() const { return current; }
    static Monitor instance;
};
} // namespace transfers
