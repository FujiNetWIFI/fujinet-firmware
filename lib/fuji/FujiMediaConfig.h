#ifndef _FUJI_MEDIA_CONFIG_
#define _FUJI_MEDIA_CONFIG_

#include "diskAccess.h"
#include "fujiHost.h"

#define MAX_DISPLAY_FILENAME_LEN 36

#define INVALID_HOST_SLOT 0xFF

class FujiMediaConfig
{
public:
    disk_access_flags_t access_mode = DISK_ACCESS_MODE_READ;
    uint8_t host_slot = INVALID_HOST_SLOT;
    char filename[MAX_FILENAME_LEN] = { '\0' };

    void reset();
    void reset(const char *filename, uint8_t hostslot, disk_access_flags_t access_mode);
};

#endif // _FUJI_MEDIA_CONFIG_
