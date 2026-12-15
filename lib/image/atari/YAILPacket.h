#ifndef YAIL_PACKET_H
#define YAIL_PACKET_H

#include "global_types.h"

#include <cstddef>
#include <cstdint>

// Headers of the YAIL packets the Atari client loads.
namespace YAILPacket
{
// version 1.1, gfx mode, image token, frame size
struct __attribute__((packed)) GrayHeader
{
    uint8_t version[3];
    uint8_t gfx;
    uint8_t token;
    u16le_t frameBytes;
};
static_assert(sizeof(GrayHeader) == 7, "YAIL gray header is 7 bytes");

// version 1.4: a palette block then an image block
struct __attribute__((packed)) GR10Header
{
    uint8_t version[3];
    uint8_t gfx;
    uint8_t blocks;
    uint8_t paletteToken;
    u32le_t paletteBytes;
    uint8_t palette[9];
    uint8_t imageToken;
    u32le_t frameBytes;
};
static_assert(sizeof(GR10Header) == 24, "YAIL gr10 header is 24 bytes");

void write_gray_header(GrayHeader &header, uint8_t gfx, size_t frameBytes);
void write_gr10_header(GR10Header &header, const uint8_t palette[9], size_t frameBytes);
} // namespace YAILPacket

#endif // YAIL_PACKET_H
