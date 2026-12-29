// Stand-in for the SD card's sizes.
#pragma once
#include <cstdint>

struct FakeSD
{
    bool running() { return true; }
    uint64_t total_bytes() { return 1000; }
    uint64_t used_bytes() { return 400; }
};
inline FakeSD fnSDFAT;
