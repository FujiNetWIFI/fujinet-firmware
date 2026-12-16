#include "AppleHiresSink.h"

namespace
{
constexpr int kDotsPerByte = 7;
constexpr int kBytesPerBank = 40;
} // namespace

const uint8_t kAppleMonoDots[16] = {0, 1};

AppleHiresSink::AppleHiresSink(uint8_t *frame, int width, int dotsPerPixel,
                               const uint8_t *patterns, int banks)
    : _frame(frame), _width(width), _dotsPerPixel(dotsPerPixel), _patterns(patterns),
      _banks(banks)
{
}

void AppleHiresSink::row(int posY, const uint8_t *indices)
{
    const size_t lineOffset =
        ((posY & 7) << 10) | (((posY >> 3) & 7) << 7) | ((posY >> 6) * kBytesPerBank);
    const int rowBytes = _banks * kBytesPerBank;
    int dotPos = 0;
    for (int posX = 0; posX < _width; posX++)
    {
        const uint8_t pattern = _patterns[indices[posX]];
        for (int dot = 0; dot < _dotsPerPixel; dot++, dotPos++)
        {
            if (!(pattern & (1 << dot)))
                continue;
            const int byteIdx = dotPos / kDotsPerByte;
            if (byteIdx >= rowBytes)
                return;
            size_t offset = lineOffset + byteIdx;
            if (_banks == 2)
                offset = (byteIdx & 1) * kPageBytes + lineOffset + byteIdx / 2;
            _frame[offset] |= static_cast<uint8_t>(1 << (dotPos % kDotsPerByte));
        }
    }
}
