#ifndef ATARI_SCREEN_FORMATS_H
#define ATARI_SCREEN_FORMATS_H

#include "ScreenFormat.h"

#include <cstdint>
#include <memory>

// The format byte a client sends; 0 is mono on every platform.
enum class ATARI_IMAGE_FORMAT : uint8_t
{
    GR8 = 0x08,
    GR9 = 0x09,
    GR10 = 0x0A,
    GR15 = 0x0F,
    THUMB = 0x88, // 8 x 8 sprite thumbnail
};

// nullptr for a byte that is not an Atari format.
std::unique_ptr<ScreenFormat> make_atari_screen_format(uint8_t format);

#endif // ATARI_SCREEN_FORMATS_H
