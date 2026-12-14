#ifndef _MEDIA_TYPE_
#define _MEDIA_TYPE_

#include <stdio.h>
#include <stdint.h>
#include "global_types.h"

enum mediatype_t : uint8_t
{
    MEDIATYPE_UNKNOWN = 0,
    MEDIATYPE_MOOF,             // flux-level floppy disk image - https://applesaucefdc.com/moof-reference/
    MEDIATYPE_DCD,              // directly connected disk, uses one of the following
    MEDIATYPE_DSK,              // flat binary .dsk file
    MEDIATYPE_DC42,             // diskcopy 4.2 .image file - https://www.discferret.com/wiki/Apple_DiskCopy_4.2
    MEDIATYPE_SIT,              // StuffIt/BinHex archive (.sit/.sea/.hqx) carrying a disk image
    MEDIATYPE_COUNT
};

// Names the type of a directory entry; the drives mount through lib/media/disk
class MediaType
{
public:
    MediaType() = delete;

    static mediatype_t discover_mediatype(const char *filename);
};

#endif // _MEDIA_TYPE_
