#ifndef ADAM_MEDIATYPE_H
#define ADAM_MEDIATYPE_H

#include <cstdint>

// The mediatype_t IDs a directory entry reports. Wire-visible, so append only.
enum mediatype_t : uint8_t
{
    MEDIATYPE_UNKNOWN = 0,
    MEDIATYPE_DDP,
    MEDIATYPE_DSK,
    MEDIATYPE_ROM,
    MEDIATYPE_COUNT
};

#endif /* ADAM_MEDIATYPE_H */
