// Stand-in for the random number generator.
#pragma once
#include <cstddef>
#include <random>

inline void esp_fill_random(void *buf, size_t len)
{
    static std::mt19937 generator;
    auto *bytes = static_cast<unsigned char *>(buf);
    while (len-- > 0)
        *bytes++ = static_cast<unsigned char>(generator());
}
