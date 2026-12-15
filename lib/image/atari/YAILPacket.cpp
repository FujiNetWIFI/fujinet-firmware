#include "YAILPacket.h"

#include <cstring>

namespace YAILPacket
{
void write_gray_header(GrayHeader &header, uint8_t gfx, size_t frameBytes)
{
    header.version[0] = 1;
    header.version[1] = 1;
    header.version[2] = 0;
    header.gfx = gfx;
    header.token = 0x03;
    header.frameBytes = static_cast<uint16_t>(frameBytes);
}

void write_gr10_header(GR10Header &header, const uint8_t palette[9], size_t frameBytes)
{
    header.version[0] = 1;
    header.version[1] = 4;
    header.version[2] = 0;
    header.gfx = 10;
    header.blocks = 2;
    header.paletteToken = 0x06;
    header.paletteBytes = 9;
    memcpy(header.palette, palette, sizeof(header.palette));
    header.imageToken = 0x07;
    header.frameBytes = static_cast<uint32_t>(frameBytes);
}
} // namespace YAILPacket
