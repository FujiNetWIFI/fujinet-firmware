#include "C64Screen.h"

#include "C64Palette.h"

namespace
{
constexpr int kColorCount = 16;
constexpr int kBitmapBytes = 8000;
constexpr int kScreenRAMBytes = 1000;
constexpr int kCellRowBytes = 320;
constexpr int kCellColumns = 40;

class C64Screen : public CellScreen
{
public:
    int cellHeight() const override { return 8; }

    int colorCount() const override { return kColorCount; }

    const float *color(int index) const override { return kC64RGB[index]; }

    // Any two of the 16 colors may share a cell.
    bool canShow(ColorPair) const override { return true; }

    size_t frameBytes() const override { return kBitmapBytes + kScreenRAMBytes; }

    // Cells in row-major order, 8 bytes each, top pixel row first.
    size_t bitmapOffset(int cellX, int posY) const override
    { return (posY / 8) * kCellRowBytes + cellX * 8 + posY % 8; }

    size_t attributeOffset(int cellX, int posY) const override
    { return kBitmapBytes + (posY / 8) * kCellColumns + cellX; }

    // The high nibble is the color of a set bit, the low nibble of a clear one.
    uint8_t attribute(ColorPair pair) const override
    { return static_cast<uint8_t>(pair.first << 4 | pair.second); }
};
} // namespace

const CellScreen &c64_hires_screen()
{
    static const C64Screen kScreen;
    return kScreen;
}
