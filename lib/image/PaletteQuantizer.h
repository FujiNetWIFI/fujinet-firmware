#ifndef PALETTE_QUANTIZER_H
#define PALETTE_QUANTIZER_H

#include "Canvas.h"
#include "ImageError.h"
#include "ScreenGeometry.h"
#include "YCC.h"

#include <cstdint>

// Picks colors of a hardware palette for an RGB canvas: k-means in YCC, each cluster snapped
// to the nearest hardware color.
class PaletteQuantizer
{
public:
    // numColors RGB triples.
    explicit PaletteQuantizer(const uint8_t *hardwareRGB, int numColors = 256)
        : _hardwareRGB(hardwareRGB), _numColors(numColors)
    {
    }

    // Luma stretch (1% cutoff) and saturation boost, in place and inside the rectangle only.
    static void enhance(Canvas &canvas, Rect content);

    // Deterministic k-means++ over every canvas pixel; counts[] is the size of each cluster
    // (numClusters <= 24).
    static IMAGE_ERROR kmeans(const Canvas &canvas, int numClusters, YCC *cents, int *counts);

    // The nine most used colors, darkest first.
    IMAGE_ERROR choose(const Canvas &canvas, uint8_t palette[9]) const;

    // The `count` (at most 16) most used colors, darkest first; short of that, black pads.
    IMAGE_ERROR chooseColors(const Canvas &canvas, uint8_t *palette, int count) const;

    uint8_t nearest(const YCC &color) const;
    YCC hardwareYCC(int index) const
    {
        return to_ycc(_hardwareRGB[index * 3], _hardwareRGB[index * 3 + 1],
                      _hardwareRGB[index * 3 + 2]);
    }

private:
    const uint8_t *_hardwareRGB;
    int _numColors;
};

#endif // PALETTE_QUANTIZER_H
