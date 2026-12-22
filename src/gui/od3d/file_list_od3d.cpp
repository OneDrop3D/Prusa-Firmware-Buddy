/// @file
#include "file_list_od3d.hpp"

namespace od3d::file_list {

State state() { return State::no_usb; }
uint32_t version() { return 0; }
bool step(bool) { return false; }
std::optional<Item> at(int) { return std::nullopt; }
int kept() { return 0; }
int total() { return 0; }
uint32_t time_of(const char *) { return 0; }
bool latest(std::span<char>, std::span<char>, uint32_t &) { return false; }

} // namespace od3d::file_list
