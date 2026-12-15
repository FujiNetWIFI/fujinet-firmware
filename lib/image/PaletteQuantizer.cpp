#include "PaletteQuantizer.h"

#include <cstring>

namespace
{
constexpr float kSaturation = 1.5f;
// chroma weight when snapping a cluster to a hardware color
constexpr float kChromaMatch = 4.0f;
constexpr int kMaxClusters = 24;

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
} // namespace

void PaletteQuantizer::enhance(Canvas &canvas, Rect content)
{
    uint32_t hist[256] = {0};
    uint32_t count = 0;
    for (int posY = content.top; posY < content.bottom; posY++)
    {
        const uint8_t *pixel = canvas.row(posY) + content.left * 3;
        for (int posX = content.left; posX < content.right; posX++, pixel += 3)
        {
            hist[static_cast<int>(to_ycc(pixel[0], pixel[1], pixel[2]).lum)]++;
            count++;
        }
    }
    if (!count)
        return;
    uint32_t cut = count / 100;
    int lowLum = 0, highLum = 255;
    for (uint32_t acc = 0; lowLum < 255; lowLum++)
    {
        acc += hist[lowLum];
        if (acc > cut)
            break;
    }
    for (uint32_t acc = 0; highLum > 0; highLum--)
    {
        acc += hist[highLum];
        if (acc > cut)
            break;
    }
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
                // quantised back to 8 bit
                pixel[chan] = static_cast<uint8_t>(clamp_float(val, 0, 255) + 0.5f);
            }
        }
    }
}

IMAGE_ERROR PaletteQuantizer::kmeans(const Canvas &canvas, int numClusters, YCC *cents,
                                     int *counts)
{
    const int numPoints = canvas.width() * canvas.height();
    ImageBuffer<float> dist2 = image_buffer<float>(numPoints);
    if (!dist2)
        return IMAGE_ERROR::NO_MEMORY;
    const uint8_t *pixels = canvas.data();
    LCG rng;
    int numCents = 1;
    cents[0] = point_at(pixels + static_cast<size_t>(rng.below(numPoints)) * 3);
    while (numCents < numClusters)
    {
        float sum = 0;
        for (int idx = 0; idx < numPoints; idx++)
        {
            YCC point = point_at(pixels + static_cast<size_t>(idx) * 3);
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
        cents[numCents++] = point_at(pixels + static_cast<size_t>(pick) * 3);
    }
    dist2.reset();
    for (int iter = 0; iter < 12; iter++)
    {
        float sums[kMaxClusters][3] = {};
        memset(counts, 0, sizeof(int) * kMaxClusters);
        for (int idx = 0; idx < numPoints; idx++)
        {
            YCC point = point_at(pixels + static_cast<size_t>(idx) * 3);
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

uint8_t PaletteQuantizer::nearest(const YCC &color) const
{
    int best = 0;
    float bestDist = 3.4e38f;
    for (int idx = 0; idx < _numColors; idx++)
    {
        float dist = ycc_dist2(color, hardwareYCC(idx), kChromaMatch);
        if (dist < bestDist)
        {
            best = idx;
            bestDist = dist;
        }
    }
    return static_cast<uint8_t>(best);
}

IMAGE_ERROR PaletteQuantizer::choose(const Canvas &canvas, uint8_t palette[9]) const
{ return chooseColors(canvas, palette, 9); }

// Several clusters often snap to one color, so k widens until `count` distinct colors turn up.
IMAGE_ERROR PaletteQuantizer::chooseColors(const Canvas &canvas, uint8_t *palette,
                                           int count) const
{
    uint8_t chosen[kMaxClusters];
    int numChosen = 0;
    for (int numClusters = count; numClusters <= kMaxClusters && numChosen < count;
         numClusters += 3)
    {
        YCC cents[kMaxClusters];
        int counts[kMaxClusters];
        IMAGE_ERROR error = kmeans(canvas, numClusters, cents, counts);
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
        numChosen = 0;
        for (int rank = 0; rank < numClusters; rank++)
        {
            int cen = order[rank];
            if (counts[cen] == 0 || numChosen == count)
                break;
            YCC color = cents[cen];
            color.chromaB /= 2;
            color.chromaR /= 2;
            uint8_t found = nearest(color);
            bool duplicate = false;
            for (int prev = 0; prev < numChosen; prev++)
                duplicate |= chosen[prev] == found;
            if (!duplicate)
                chosen[numChosen++] = found;
        }
    }
    while (numChosen < count)
        chosen[numChosen++] = 0;
    for (int outer = 1; outer < count; outer++)
    { // stable sort by luma, darkest first
        uint8_t key = chosen[outer];
        float lumKey = hardwareYCC(key).lum;
        int inner = outer - 1;
        while (inner >= 0 && hardwareYCC(chosen[inner]).lum > lumKey)
        {
            chosen[inner + 1] = chosen[inner];
            inner--;
        }
        chosen[inner + 1] = key;
    }
    memcpy(palette, chosen, count);
    return IMAGE_ERROR::NONE;
}
