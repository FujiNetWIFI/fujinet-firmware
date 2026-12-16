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
    static constexpr int kMaxClusters = 24;

    // numColors RGB triples.
    explicit PaletteQuantizer(const uint8_t *hardwareRGB, int numColors = 256)
        : _hardwareRGB(hardwareRGB), _numColors(numColors)
    {
    }

    // Luma stretch (1% cutoff) and saturation boost, in place and inside the rectangle only.
    static void enhance(Canvas &canvas, Rect content);

    // Deterministic k-means++ over the pixels of the content rectangle; counts[] is the
    // size of each cluster (numClusters <= kMaxClusters).
    static IMAGE_ERROR kmeans(const Canvas &canvas, Rect content, int numClusters, YCC *cents,
                              int *counts);

    // The nine most used colors, darkest first.
    IMAGE_ERROR choose(const Canvas &canvas, Rect content, uint8_t palette[9]) const;

    // The `count` (at most 16) most used colors of the content, darkest first; short of that,
    // black pads. One of them is black if the canvas has a letterbox to draw.
    IMAGE_ERROR chooseColors(const Canvas &canvas, Rect content, uint8_t *palette,
                             int count) const;

    uint8_t nearest(const YCC &color) const;
    // The hardware color for a k-means center, whose chroma is doubled.
    uint8_t snap(const YCC &center) const;
    YCC hardwareYCC(int index) const
    {
        return to_ycc(_hardwareRGB[index * 3], _hardwareRGB[index * 3 + 1],
                      _hardwareRGB[index * 3 + 2]);
    }

private:
    const uint8_t *_hardwareRGB;
    int _numColors;
};

// Distinct hardware colors in the order added.
class ColorSet
{
public:
    // Ignored if already present or full.
    void add(uint8_t color)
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
    uint8_t operator[](int idx) const { return _colors[idx]; }

private:
    uint8_t _colors[PaletteQuantizer::kMaxClusters];
    int _size = 0;
};

#endif // PALETTE_QUANTIZER_H
