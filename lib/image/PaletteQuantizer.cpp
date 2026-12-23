#include "PaletteQuantizer.h"

#include "LevelHistogram.h"

#include <cstring>

namespace
{
constexpr float kSaturation = 1.5f;
// chroma weight when snapping a cluster to a hardware color
constexpr float kChromaMatch = 4.0f;

// Deterministic, so the same picture always gets the same palette.
struct LCG
{
    uint32_t state = 1;
    uint32_t next()
    {
        state = state * 1664525u + 1013904223u;
        return state >> 8; // 24 bits
    }
    uint32_t below(uint32_t limit)
    { return static_cast<uint32_t>((static_cast<uint64_t>(next()) * limit) >> 24); }
    float unit() { return static_cast<float>(next()) / 16777216.0f; }
};

// Chroma is doubled, so it weighs 4 in the squared distance.
YCC point_at(const uint8_t *pixel)
{
    YCC point = to_ycc(pixel[0], pixel[1], pixel[2]);
    point.chromaB *= 2;
    point.chromaR *= 2;
    return point;
}

// Distinct hardware colors in the order added.
class ColorSet
{
public:
    // Ignored if already present or full.
    void add(uint16_t color)
    {
        if (_size == PaletteQuantizer::kMaxClusters)
            return;
        for (int idx = 0; idx < _size; idx++)
        {
            if (_colors[idx] == color)
                return;
        }
        _colors[_size++] = color;
    }
    int size() const { return _size; }
    uint16_t operator[](int idx) const { return _colors[idx]; }

private:
    uint16_t _colors[PaletteQuantizer::kMaxClusters];
    int _size = 0;
};
} // namespace

void PaletteQuantizer::enhance(Canvas &canvas, Rect content)
{
    LevelHistogram hist;
    for (int posY = content.top; posY < content.bottom; posY++)
    {
        const uint8_t *pixel = canvas.row(posY) + content.left * 3;
        for (int posX = content.left; posX < content.right; posX++, pixel += 3)
        {
            hist.add(static_cast<uint8_t>(to_ycc(pixel[0], pixel[1], pixel[2]).lum));
        }
    }
    if (!hist.count())
        return;
    const LevelRange range = hist.clipped();
    int lowLum = range.low;
    const int highLum = range.high;
    float gain = 1.0f;
    if (highLum > lowLum)
        gain = 255.0f / static_cast<float>(highLum - lowLum);
    else
        lowLum = 0;
    for (int posY = content.top; posY < content.bottom; posY++)
    {
        uint8_t *pixel = canvas.row(posY) + content.left * 3;
        for (int posX = content.left; posX < content.right; posX++, pixel += 3)
        {
            float lum = to_ycc(pixel[0], pixel[1], pixel[2]).lum;
            float lumStretched = (lum - static_cast<float>(lowLum)) * gain;
            for (int chan = 0; chan < 3; chan++)
            {
                float val =
                    (static_cast<float>(pixel[chan]) - static_cast<float>(lowLum)) * gain;
                val = lumStretched + (val - lumStretched) * kSaturation;
                // quantized back to 8 bit
                pixel[chan] = static_cast<uint8_t>(clamp_float(val, 0, 255) + 0.5f);
            }
        }
    }
}

IMAGE_ERROR PaletteQuantizer::kmeans(const Canvas &canvas, Rect content, int numClusters,
                                     YCC *cents, int *counts)
{
    if (numClusters < 1 || numClusters > kMaxClusters)
        return IMAGE_ERROR::UNSUPPORTED;
    // A very thin picture can round to no pixels at all.
    if (content.right <= content.left || content.bottom <= content.top)
        content = {0, 0, canvas.width(), canvas.height()};
    const int contentWidth = content.right - content.left;
    const int numPoints = contentWidth * (content.bottom - content.top);
    ImageBuffer<float> dist2 = image_buffer<float>(numPoints);
    if (!dist2)
        return IMAGE_ERROR::NO_MEMORY;
    const auto pointAt = [&](int idx) {
        const uint8_t *row = canvas.row(content.top + idx / contentWidth);
        return point_at(row + (content.left + idx % contentWidth) * 3);
    };
    LCG rng;
    int numCents = 1;
    cents[0] = pointAt(static_cast<int>(rng.below(numPoints)));
    while (numCents < numClusters)
    {
        float sum = 0;
        for (int idx = 0; idx < numPoints; idx++)
        {
            YCC point = pointAt(idx);
            float best = 3.4e38f;
            if (numCents == 1)
            {
                best = ycc_dist2(point, cents[0], 1);
            }
            else
            {
                best = dist2[idx];
                float last = ycc_dist2(point, cents[numCents - 1], 1);
                if (last < best)
                    best = last;
            }
            dist2[idx] = best;
            sum += best;
        }
        if (sum == 0)
            break;
        float target = rng.unit() * sum;
        int pick = 0;
        for (; pick < numPoints - 1 && target > dist2[pick]; pick++)
            target -= dist2[pick];
        cents[numCents++] = pointAt(pick);
    }
    dist2.reset();
    for (int iter = 0; iter < 12; iter++)
    {
        float sums[kMaxClusters][3] = {};
        memset(counts, 0, sizeof(int) * numClusters);
        for (int idx = 0; idx < numPoints; idx++)
        {
            YCC point = pointAt(idx);
            int best = 0;
            float bestDist = 3.4e38f;
            for (int cen = 0; cen < numCents; cen++)
            {
                float dist = ycc_dist2(point, cents[cen], 1);
                if (dist < bestDist)
                {
                    best = cen;
                    bestDist = dist;
                }
            }
            counts[best]++;
            sums[best][0] += point.lum;
            sums[best][1] += point.chromaB;
            sums[best][2] += point.chromaR;
        }
        for (int cen = 0; cen < numCents; cen++)
            if (counts[cen] > 0)
                cents[cen] = {sums[cen][0] / counts[cen], sums[cen][1] / counts[cen],
                              sums[cen][2] / counts[cen]};
    }
    for (int cen = numCents; cen < numClusters; cen++)
        counts[cen] = 0;
    return IMAGE_ERROR::NONE;
}

uint16_t PaletteQuantizer::snap(const YCC &center) const
{
    YCC color = center;
    color.chromaB /= 2;
    color.chromaR /= 2;
    return nearest(color);
}

uint16_t PaletteQuantizer::nearest(const YCC &color) const
{
    int best = 0;
    float bestDist = 3.4e38f;
    for (int idx = 0; idx < _numColors; idx += _stride)
    {
        float dist = ycc_dist2(color, hardwareYCC(idx), kChromaMatch);
        if (dist < bestDist)
        {
            best = idx;
            bestDist = dist;
        }
    }
    return static_cast<uint16_t>(best);
}

// Several clusters often snap to one color, or to the excluded one, so k widens until `count`
// distinct colors turn up.
IMAGE_ERROR PaletteQuantizer::chooseColors(const Canvas &canvas, Rect content,
                                           uint16_t *palette, int count,
                                           std::optional<uint16_t> excluded) const
{
    const bool letterboxed = content.left > 0 || content.top > 0 ||
                             content.right < canvas.width() ||
                             content.bottom < canvas.height();
    ColorSet chosen;
    for (int numClusters = count; numClusters <= kMaxClusters && chosen.size() < count;
         numClusters += 3)
    {
        YCC cents[kMaxClusters];
        int counts[kMaxClusters];
        IMAGE_ERROR error = kmeans(canvas, content, numClusters, cents, counts);
        if (error != IMAGE_ERROR::NONE)
            return error;
        int order[kMaxClusters];
        for (int idx = 0; idx < numClusters; idx++)
            order[idx] = idx;
        for (int outer = 1; outer < numClusters; outer++)
        { // stable insertion sort, descending count
            int key = order[outer], inner = outer - 1;
            while (inner >= 0 && counts[order[inner]] < counts[key])
            {
                order[inner + 1] = order[inner];
                inner--;
            }
            order[inner + 1] = key;
        }
        chosen = ColorSet();
        const uint16_t black = nearest({0, 0, 0});
        if (letterboxed && excluded != black)
            chosen.add(black);
        for (int rank = 0; rank < numClusters; rank++)
        {
            int cen = order[rank];
            if (counts[cen] == 0 || chosen.size() == count)
                break;
            const uint16_t snapped = snap(cents[cen]);
            if (snapped != excluded)
                chosen.add(snapped);
        }
    }
    uint16_t sorted[kMaxClusters];
    int numSorted = chosen.size();
    for (int idx = 0; idx < numSorted; idx++)
        sorted[idx] = chosen[idx];
    while (numSorted < count)
        sorted[numSorted++] = 0;
    for (int outer = 1; outer < count; outer++)
    { // stable sort by luma, darkest first
        uint16_t key = sorted[outer];
        float lumKey = hardwareYCC(key).lum;
        int inner = outer - 1;
        while (inner >= 0 && hardwareYCC(sorted[inner]).lum > lumKey)
        {
            sorted[inner + 1] = sorted[inner];
            inner--;
        }
        sorted[inner + 1] = key;
    }
    memcpy(palette, sorted, count * sizeof(sorted[0]));
    return IMAGE_ERROR::NONE;
}
