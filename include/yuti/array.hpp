#ifndef YUTI_ARRAY_HPP
#define YUTI_ARRAY_HPP

#include <stddef.h>

// Accept a fixed array only. A pointer cannot carry its element count.
template<typename T, size_t N>
constexpr size_t array_count(const T (&)[N]) noexcept {
    return N;
}

#endif
