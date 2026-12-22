#pragma once
// Inclus avant tout : ce que libstdc++ tire d'elle-même, et les en-têtes C++ que des en-têtes de la carte incluent sous
// extern "C". strlen n'est pas constexpr dans libc++ (e2ee.hpp) : les en-têtes qui nomment std::strlen viennent avant.
#include <algorithm>
#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#define strlen __builtin_strlen
