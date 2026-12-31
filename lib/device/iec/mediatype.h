#ifndef IEC_MEDIATYPE_H
#define IEC_MEDIATYPE_H

#include <cstdint>

// The mediatype_t IDs a directory entry reports. Wire-visible, so append only.
enum mediatype_t : uint8_t
{
    MEDIATYPE_UNKNOWN = 0,
    MEDIATYPE_PRG,
    MEDIATYPE_D64,
    MEDIATYPE_D71,
    MEDIATYPE_D81,
    MEDIATYPE_COUNT
};

struct IECFileType
{
    const char *extension;
    mediatype_t type;
};

inline constexpr IECFileType IEC_FILE_TYPES[] = {
    {".prg", MEDIATYPE_PRG},
    {".d64", MEDIATYPE_D64},
    {".d71", MEDIATYPE_D71},
    {".d81", MEDIATYPE_D81},
};

#endif /* IEC_MEDIATYPE_H */
