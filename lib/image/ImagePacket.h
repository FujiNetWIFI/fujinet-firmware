#ifndef IMAGE_PACKET_H
#define IMAGE_PACKET_H

#include "ImageError.h"
#include "ImageMemory.h"

#include <cstddef>
#include <cstdint>

// The bytes a screen format hands to the host; about 54 KB at most.
struct ImagePacket
{
    ImageBuffer<uint8_t> data;
    size_t size = 0;

    // Zero-filled.
    IMAGE_ERROR allocate(size_t bytes)
    {
        data = image_buffer<uint8_t>(bytes);
        size = data ? bytes : 0;
        return data ? IMAGE_ERROR::NONE : IMAGE_ERROR::NO_MEMORY;
    }
};

#endif // IMAGE_PACKET_H
