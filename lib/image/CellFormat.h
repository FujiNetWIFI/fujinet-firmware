#ifndef CELL_FORMAT_H
#define CELL_FORMAT_H

#include "CellScreen.h"
#include "IndexedFormat.h"

// A screen of a bitmap plus two colors per cell. Each cell takes the pair whose blends come
// nearest its pixels, then Floyd-Steinberg dithers it with that pair.
class CellFormat : public IndexedFormat
{
public:
    // The screen must outlive the format.
    CellFormat(const IndexedSettings &settings, const CellScreen &screen)
        : IndexedFormat(settings), _screen(screen)
    {
    }

protected:
    bool isGrayCanvas() const override { return false; }
    size_t pixelBytes(const Canvas &canvas, const DisplayColors &colors) const override;
    IMAGE_ERROR writePixels(const Canvas &canvas, Rect content, const DisplayColors &colors,
                            uint8_t *frame) const override;

private:
    const CellScreen &_screen;
};

#endif // CELL_FORMAT_H
