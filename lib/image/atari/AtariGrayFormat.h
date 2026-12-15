#ifndef ATARI_GRAY_FORMAT_H
#define ATARI_GRAY_FORMAT_H

#include "GrayScreenFormat.h"

enum class ATARI_GRAY_MODE : uint8_t
{
    GR8,  // 320 x 220, 1 bit
    GR9,  // 80 x 220, 16 luminances
    GR15, // 160 x 220, 4 grays
};

// The gray modes: one dithering pass over a gray canvas against the grays the mode displays.
// Contrast is always on for GR15.
class AtariGrayFormat : public GrayScreenFormat
{
public:
    explicit AtariGrayFormat(ATARI_GRAY_MODE mode) : _mode(mode) {}

    ScreenGeometry geometry() const override;
    IMAGE_ERROR render(Canvas &canvas, Rect content, ImagePacket &out) override;

private:
    ATARI_GRAY_MODE _mode;
};

#endif // ATARI_GRAY_FORMAT_H
