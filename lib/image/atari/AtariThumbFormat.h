#ifndef ATARI_THUMB_FORMAT_H
#define ATARI_THUMB_FORMAT_H

#include "ScreenFormat.h"

// A list thumbnail drawn with the four players and the missiles (as a fifth player), each one
// color: 8 rows each for P0-P3 and the missiles, then an Atari color for each, 45 bytes. A
// sprite pixel is one color clock wide, about 1.7 scan lines, so a square cover is 5 pixels
// wide by 8 lines and the picture is stretched into it.
class AtariThumbFormat : public ScreenFormat
{
public:
    static constexpr size_t kThumbBytes = 45;

    ScreenGeometry geometry() const override;
    CANVAS_KIND canvasKind() const override { return CANVAS_KIND::RGB; }
    // "bg=N": the Atari color of the row background, 0-255; pixels closest to it stay empty.
    // "crop" is refused: the thumbnail always fills the canvas.
    IMAGE_ERROR setOption(std::string_view name, std::string_view value) override;
    IMAGE_ERROR render(Canvas &canvas, Rect content, ImagePacket &out) override;

private:
    uint8_t _background = 0;
};

#endif // ATARI_THUMB_FORMAT_H
