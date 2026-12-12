#include "FujiMediaConfig.h"

void FujiMediaConfig::reset()
{
    host_slot = INVALID_HOST_SLOT;
    filename[0] = '\0';
    access_mode = DISK_ACCESS_MODE_READ;
}

void FujiMediaConfig::reset(const char *fname, uint8_t hostslot, disk_access_flags_t mode)
{
    host_slot = hostslot;
    access_mode = (disk_access_flags_t)(mode & ~DISK_ACCESS_MODE_MOUNTED);
}
