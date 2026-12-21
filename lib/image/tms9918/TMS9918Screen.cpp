#include "TMS9918Screen.h"

#include "TMS9918Palette.h"

namespace
{
constexpr int kColorCount = 16;
constexpr int kTableBytes = 6144;
constexpr int kBankBytes = 2048;

class TMS9918Screen : public CellScreen
{
public:
    int cellHeight() const override { return 1; }

    int colorCount() const override { return kColorCount; }

    const float *color(int index) const override { return kTMS9918RGB[index]; }

    // Color 0 is transparent.
    bool canShow(ColorPair pair) const override { return pair.first >= 1 && pair.second >= 1; }

    size_t frameBytes() const override { return kTableBytes * 2; }

    // Pattern n of bank posY / 64 is the cell at row (posY / 8) % 8, column cellX.
    size_t bitmapOffset(int cellX, int posY) const override
    { return (posY / 64) * kBankBytes + ((posY / 8) % 8 * 32 + cellX) * 8 + posY % 8; }

    size_t attributeOffset(int cellX, int posY) const override
    { return kTableBytes + bitmapOffset(cellX, posY); }

    uint8_t attribute(ColorPair pair) const override
    { return static_cast<uint8_t>(pair.first << 4 | pair.second); }
};
} // namespace

const CellScreen &tms9918_screen()
{
    static const TMS9918Screen kScreen;
    return kScreen;
}
