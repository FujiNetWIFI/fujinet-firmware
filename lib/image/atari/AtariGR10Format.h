#ifndef ATARI_GR10_FORMAT_H
#define ATARI_GR10_FORMAT_H

#include "ScreenFormat.h"

// Graphics 10 (GTIA mode 10): 80 x 220, nine colors chosen per image. Pixel values 0-3 select
// P0-P3, 4-7 PF0-PF3, 8 BAK, the order of the OS color shadows, so the client copies the
// nine-byte palette straight there.
class AtariGR10Format : public ScreenFormat
{
public:
    ScreenGeometry geometry() const override;
    CANVAS_KIND canvasKind() const override { return CANVAS_KIND::RGB; }
    IMAGE_ERROR render(Canvas &canvas, Rect content, ImagePacket &out) override;
};

#endif // ATARI_GR10_FORMAT_H
