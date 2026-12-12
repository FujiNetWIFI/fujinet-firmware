#ifndef _DISK_ACCESS_
#define _DISK_ACCESS_

#define MAX_FILENAME_LEN 256

enum disk_access_flags_t {
    DISK_ACCESS_MODE_INVALID = 0x00,
    DISK_ACCESS_MODE_READ    = 0x01,
    DISK_ACCESS_MODE_WRITE   = 0x02,
    DISK_ACCESS_MODE_MOUNTED = 0x40,
};

#endif // _DISK_ACCESS_
