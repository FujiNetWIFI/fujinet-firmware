#ifndef SIO_MEDIATYPE_H
#define SIO_MEDIATYPE_H

#include <cstdint>

// The mediatype_t IDs a directory entry reports. Wire-visible, so append only.
enum mediatype_t : uint8_t
{
    MEDIATYPE_UNKNOWN = 0,
    MEDIATYPE_ATR,
    MEDIATYPE_ATX,
    MEDIATYPE_XEX,
    MEDIATYPE_CAS,
    MEDIATYPE_WAV,
    MEDIATYPE_COUNT
};

#endif /* SIO_MEDIATYPE_H */
