#ifndef MAC_MEDIATYPE_H
#define MAC_MEDIATYPE_H

#include <cstdint>

// The mediatype_t IDs a directory entry reports. Wire-visible, so append only;
// DCD is never reported but keeps its number.
enum mediatype_t : uint8_t
{
    MEDIATYPE_UNKNOWN = 0,
    MEDIATYPE_MOOF,
    MEDIATYPE_DCD,
    MEDIATYPE_DSK,
    MEDIATYPE_DC42,
    MEDIATYPE_SIT,
    MEDIATYPE_COUNT
};

#endif /* MAC_MEDIATYPE_H */
