#ifndef LYNX_MEDIATYPE_H
#define LYNX_MEDIATYPE_H

#include <cstdint>

// The mediatype_t IDs a directory entry reports. Wire-visible, so values never change.
enum mediatype_t : uint8_t
{
    MEDIATYPE_UNKNOWN = 0,
    MEDIATYPE_ROM = 3,
};

#endif /* LYNX_MEDIATYPE_H */
