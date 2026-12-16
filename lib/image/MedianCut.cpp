#include "MedianCut.h"

#include "ImageMemory.h"

namespace
{
constexpr int kLevels = 32;
constexpr int kBins = kLevels * kLevels * kLevels;

inline int bin_of(const int coord[3]) { return (coord[0] << 10) | (coord[1] << 5) | coord[2]; }

// 5-bit level back to 8 bits, so 31 is 255.
inline int expand(int level) { return (level << 3) | (level >> 2); }

// A block of the histogram, shrunk to the bins that are used.
struct Box
{
    int low[3];
    int high[3];
    uint32_t pop;

    int extent(int axis) const { return high[axis] - low[axis]; }

    int longestAxis() const
    {
        int axis = 0;
        for (int next = 1; next < 3; next++)
            if (extent(next) > extent(axis))
                axis = next;
        return axis;
    }

    // Splittable boxes with more pixels and more spread go first.
    uint32_t score() const { return pop * static_cast<uint32_t>(extent(longestAxis())); }
};

// Visits every bin inside the box.
template <typename Visit>
void each_bin(const uint32_t *hist, const Box &box, Visit visit)
{
    int coord[3];
    for (coord[0] = box.low[0]; coord[0] <= box.high[0]; coord[0]++)
        for (coord[1] = box.low[1]; coord[1] <= box.high[1]; coord[1]++)
            for (coord[2] = box.low[2]; coord[2] <= box.high[2]; coord[2]++)
            {
                uint32_t count = hist[bin_of(coord)];
                if (count)
                    visit(coord, count);
            }
}

// Tightens the box around its used bins and counts their pixels.
void measure(const uint32_t *hist, Box &box)
{
    Box tight = {{kLevels, kLevels, kLevels}, {-1, -1, -1}, 0};
    each_bin(hist, box, [&](const int coord[3], uint32_t count) {
        for (int axis = 0; axis < 3; axis++)
        {
            if (coord[axis] < tight.low[axis])
                tight.low[axis] = coord[axis];
            if (coord[axis] > tight.high[axis])
                tight.high[axis] = coord[axis];
        }
        tight.pop += count;
    });
    box = tight;
}

// Cuts the box at the median pixel along its longest axis; the new box takes the upper part.
Box split(const uint32_t *hist, Box &box)
{
    const int axis = box.longestAxis();
    uint32_t marginal[kLevels] = {};
    each_bin(hist, box,
             [&](const int coord[3], uint32_t count) { marginal[coord[axis]] += count; });
    int cut = box.low[axis];
    uint32_t seen = marginal[cut];
    while (cut < box.high[axis] - 1 && seen * 2 < box.pop)
        seen += marginal[++cut];
    Box upper = box;
    box.high[axis] = cut;
    upper.low[axis] = cut + 1;
    measure(hist, box);
    measure(hist, upper);
    return upper;
}
} // namespace

IMAGE_ERROR MedianCut::build(const Canvas &canvas, uint8_t *rgb, int &count)
{
    ImageBuffer<uint32_t> hist = image_buffer<uint32_t>(kBins);
    if (!hist)
        return IMAGE_ERROR::NO_MEMORY;
    const size_t numPixels = static_cast<size_t>(canvas.width()) * canvas.height();
    const uint8_t *pixel = canvas.data();
    for (size_t idx = 0; idx < numPixels; idx++, pixel += 3)
    {
        const int coord[3] = {pixel[0] >> 3, pixel[1] >> 3, pixel[2] >> 3};
        hist[bin_of(coord)]++;
    }

    ImageBuffer<Box> boxes = image_buffer<Box>(kMaxColors);
    if (!boxes)
        return IMAGE_ERROR::NO_MEMORY;
    int numBoxes = 1;
    boxes[0] = {{0, 0, 0}, {kLevels - 1, kLevels - 1, kLevels - 1}, 0};
    measure(hist.get(), boxes[0]);
    while (numBoxes < kMaxColors)
    {
        int pick = 0;
        for (int idx = 1; idx < numBoxes; idx++)
            if (boxes[idx].score() > boxes[pick].score())
                pick = idx;
        if (boxes[pick].score() == 0)
            break;
        boxes[numBoxes++] = split(hist.get(), boxes[pick]);
    }

    for (int idx = 0; idx < numBoxes; idx++)
    {
        uint32_t sums[3] = {0, 0, 0};
        each_bin(hist.get(), boxes[idx], [&](const int coord[3], uint32_t weight) {
            for (int axis = 0; axis < 3; axis++)
                sums[axis] += weight * static_cast<uint32_t>(expand(coord[axis]));
        });
        const uint32_t pop = boxes[idx].pop ? boxes[idx].pop : 1;
        for (int axis = 0; axis < 3; axis++)
            rgb[idx * 3 + axis] = static_cast<uint8_t>((sums[axis] + pop / 2) / pop);
    }
    count = numBoxes;
    return IMAGE_ERROR::NONE;
}
