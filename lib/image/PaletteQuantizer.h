#ifndef PALETTE_QUANTIZER_H
#define PALETTE_QUANTIZER_H

#include "Canvas.h"
#include "ImageError.h"
#include "Rect.h"
#include "YCC.h"

#include <cstdint>
#include <optional>

// Picks colors of a hardware palette for an RGB canvas: k-means in YCC, each cluster snapped
// to the nearest hardware color. Only every stride-th entry is offered; a color is its entry's
// index.
class PaletteQuantizer
{
public:
    static constexpr int kMaxClusters = 24;

    // numColors RGB triples.
    PaletteQuantizer(const uint8_t *hardwareRGB, int numColors, int stride)
        : _hardwareRGB(hardwareRGB), _numColors(numColors), _stride(stride)
    {
    }

    // Luma stretch (1% cutoff) and saturation boost, in place and inside the rectangle only.
    static void enhance(Canvas &canvas, Rect content);

    // Deterministic k-means++ over the pixels of the content rectangle; counts[] is the
    // size of each cluster (numClusters <= kMaxClusters).
    static IMAGE_ERROR kmeans(const Canvas &canvas, Rect content, int numClusters, YCC *cents,
                              int *counts);

    // The `count` most used colors of the content, darkest first; short of that, color 0
    // pads. One of them is black if the canvas has a letterbox to draw, unless black is the
    // excluded color. The excluded color is never one of them.
    IMAGE_ERROR chooseColors(const Canvas &canvas, Rect content, uint16_t *palette, int count,
                             std::optional<uint16_t> excluded) const;

    uint16_t nearest(const YCC &color) const;
    // The hardware color for a k-means center, whose chroma is doubled.
    uint16_t snap(const YCC &center) const;
    YCC hardwareYCC(int index) const
    {
        return to_ycc(_hardwareRGB[index * 3], _hardwareRGB[index * 3 + 1],
                      _hardwareRGB[index * 3 + 2]);
    }

private:
    const uint8_t *_hardwareRGB;
    int _numColors;
    int _stride;
};

#endif // PALETTE_QUANTIZER_H
