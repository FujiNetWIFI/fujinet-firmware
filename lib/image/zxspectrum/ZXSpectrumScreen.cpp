#include "ZXSpectrumScreen.h"

#include "ZXSpectrumPalette.h"

namespace
{
constexpr int kColorCount = 16;
constexpr int kBrightFirst = 8;
constexpr int kBitmapBytes = 6144;
constexpr int kAttributeBytes = 768;
constexpr int kThirdBytes = 2048;
constexpr int kPixelRowBytes = 256;
constexpr int kCellRowBytes = 32;

class ZXSpectrumScreen : public CellScreen
{
public:
    int cellHeight() const override { return 8; }

    int colorCount() const override { return kColorCount; }

    const float *color(int index) const override { return kZXSpectrumRGB[index]; }

    // BRIGHT is one bit for both colors of a cell.
    bool canShow(ColorPair pair) const override
    { return (pair.first < kBrightFirst) == (pair.second < kBrightFirst); }

    size_t frameBytes() const override { return kBitmapBytes + kAttributeBytes; }

    // Thirds of 64 rows, then the row within a cell, then the cell row within the third.
    size_t bitmapOffset(int cellX, int posY) const override
    {
        return (posY / 64) * kThirdBytes + (posY % 8) * kPixelRowBytes +
               ((posY / 8) % 8) * kCellRowBytes + cellX;
    }

    size_t attributeOffset(int cellX, int posY) const override
    { return kBitmapBytes + (posY / 8) * kCellRowBytes + cellX; }

    uint8_t attribute(ColorPair pair) const override
    {
        const int bright = pair.first >= kBrightFirst ? 1 : 0;
        const int paper = pair.second % kBrightFirst;
        const int ink = pair.first % kBrightFirst;
        return static_cast<uint8_t>(bright << 6 | paper << 3 | ink);
    }
};
} // namespace

const CellScreen &zx_spectrum_screen()
{
    static const ZXSpectrumScreen kScreen;
    return kScreen;
}
