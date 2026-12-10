#include "FluxMedia.h"

#include <cstring>

FluxMedia::~FluxMedia()
{
    for (FluxTrack &track : _tracks)
        if (track.bits != nullptr)
            _psram.deallocate(track.bits, track.byteCount);
}

error_is_true FluxMedia::allocateTrack(uint8_t index, uint32_t byteCount)
{
    void *memory = _psram.allocate(byteCount);
    if (memory == nullptr)
        RETURN_ERROR_AS_TRUE();

    memset(memory, 0, byteCount);
    _tracks[index].bits = static_cast<uint8_t *>(memory);
    _tracks[index].byteCount = byteCount;
    RETURN_SUCCESS_AS_FALSE();
}
