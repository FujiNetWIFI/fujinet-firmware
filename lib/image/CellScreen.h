#ifndef CELL_SCREEN_H
#define CELL_SCREEN_H

#include <cstddef>
#include <cstdint>

// The two colors of a cell; a set bitmap bit shows first, a clear one second.
struct ColorPair
{
    int first;
    int second;
};

// A screen of a 1 bit bitmap and two colors per cell, a cell being 8 pixels wide. The
// offsets say where a cell's bitmap byte and attribute byte sit in the frame.
class CellScreen
{
public:
    virtual ~CellScreen() = default;
    virtual int cellHeight() const = 0;
    virtual int colorCount() const = 0;
    // RGB, three floats.
    virtual const float *color(int index) const = 0;
    // Whether an attribute can hold the pair.
    virtual bool canShow(ColorPair pair) const = 0;
    virtual size_t frameBytes() const = 0;
    // For the bitmap byte of pixel row posY in cell column cellX.
    virtual size_t bitmapOffset(int cellX, int posY) const = 0;
    virtual size_t attributeOffset(int cellX, int posY) const = 0;
    virtual uint8_t attribute(ColorPair pair) const = 0;
};

#endif // CELL_SCREEN_H
