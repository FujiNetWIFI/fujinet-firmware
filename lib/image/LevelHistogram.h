#ifndef LEVEL_HISTOGRAM_H
#define LEVEL_HISTOGRAM_H

#include <cstdint>

struct LevelRange
{
    int low = 0;
    int high = 255;
};

// Counts of 8-bit levels; clipped() gives the levels past the darkest and brightest 1%.
class LevelHistogram
{
public:
    void add(uint8_t level)
    {
        _bins[level]++;
        _count++;
    }
    uint32_t count() const { return _count; }
    LevelRange clipped() const;

private:
    uint32_t _bins[256] = {};
    uint32_t _count = 0;
};

#endif // LEVEL_HISTOGRAM_H
