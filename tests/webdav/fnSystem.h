// Stand-in for lib/hardware/fnSystem.h: the random number generator.
#pragma once
#include <cstdint>
#include <random>

struct SystemManager
{
    std::mt19937 generator;
    uint32_t random() { return generator(); }
};
inline SystemManager fnSystem;
