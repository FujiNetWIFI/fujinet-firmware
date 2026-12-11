#ifndef IWM_MEDIATYPE_H
#define IWM_MEDIATYPE_H

#include <cstdint>

// The mediatype_t IDs a directory entry reports. Wire-visible, so append only;
// DO, DSK, and 2MG are no longer reported but keep their numbers.
enum mediatype_t : uint8_t
{
    MEDIATYPE_UNKNOWN = 0,
    MEDIATYPE_DO,
    MEDIATYPE_DSK,
    MEDIATYPE_PO,
    MEDIATYPE_WOZ,
    MEDIATYPE_2MG,
    MEDIATYPE_COUNT
};

#endif /* IWM_MEDIATYPE_H */
