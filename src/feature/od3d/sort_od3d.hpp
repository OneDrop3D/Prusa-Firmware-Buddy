/// @file
/// Tri par insertion, stable. Nos listes ont 64 valeurs au plus : std::sort et std::stable_sort pèsent 0,4 à 0,8 Ko de
/// flash par type trié, pour rien.
#pragma once

#include <cstddef>
#include <functional>
#include <span>

namespace od3d {

template <class T, class Less = std::less<T>>
constexpr void insertion_sort(std::span<T> v, Less less = {}) {
    for (size_t i = 1; i < v.size(); ++i) {
        const T moved = v[i];
        size_t j = i;
        for (; j > 0 && less(moved, v[j - 1]); --j) {
            v[j] = v[j - 1];
        }
        v[j] = moved;
    }
}

} // namespace od3d
