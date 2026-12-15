#ifndef ATARI_GRAY_FORMAT_H
#define ATARI_GRAY_FORMAT_H

#include "ScreenFormat.h"

enum class ATARI_GRAY_MODE : uint8_t
{
    GR8,  // 320 x 220, 1 bit
    GR9,  // 80 x 220, 16 luminances
    GR15, // 160 x 220, 4 grays
};

// The gray modes: one dithering pass over a gray canvas against the grays the mode displays.
class AtariGrayFormat : public ScreenFormat
{
public:
    explicit AtariGrayFormat(ATARI_GRAY_MODE mode) : _mode(mode) {}

    ScreenGeometry geometry() const override;
    CANVAS_KIND canvasKind() const override { return CANVAS_KIND::GRAY; }
    // "contrast": stretch the levels (1% cutoff); always on for GR15.
    IMAGE_ERROR setOption(std::string_view name, std::string_view value) override;
    IMAGE_ERROR render(Canvas &canvas, Rect content, ImagePacket &out) override;

private:
    ATARI_GRAY_MODE _mode;
    bool _contrast = false;
};

#endif // ATARI_GRAY_FORMAT_H
