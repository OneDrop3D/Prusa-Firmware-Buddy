/// @file
/// OneDrop3D: std::find, any_of, all_of and the others look at one element per turn.
/// In libstdc++, the loop on arrays is unrolled: the condition is copied seven times at each call, 150 to 270 bytes.
/// First of the precompiled headers: it has to come before <bits/stl_algobase.h>, which then prefers this one (more constrained).
#pragma once

#ifdef __cplusplus
    #include <bits/stl_iterator_base_types.h>

namespace std {

template <typename Iterator, typename Predicate>
    requires true
constexpr Iterator __find_if(Iterator first, Iterator last, Predicate pred, random_access_iterator_tag) {
    while (first != last && !pred(first)) {
        ++first;
    }
    return first;
}

} // namespace std
#endif
