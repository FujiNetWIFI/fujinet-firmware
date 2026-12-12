#ifndef FUJIDISKDRIVE_H
#define FUJIDISKDRIVE_H

#include "bus.h"
#include "media.h"
#include "disk/BlockMedia.h"

#define MAX_FILENAME_LEN 256

enum mediatype_t : uint8_t;
class fujiHost;

enum disk_access_flags_t {
    DISK_ACCESS_MODE_INVALID = 0x00,
    DISK_ACCESS_MODE_READ    = 0x01,
    DISK_ACCESS_MODE_WRITE   = 0x02,
    DISK_ACCESS_MODE_MOUNTED = 0x40,
};

// The contract every bus's disk drive implements; the authority on what it has mounted.
class FujiDiskDrive : public DiskDriveBase
{
protected:
    std::unique_ptr<DiskDriveMedia> _media;

public:
    using DiskDriveBase::DiskDriveBase;

    // Holds the disk that boots CONFIG.
    bool isConfigDevice = false;

    // On success the mounted media closes fileh later; on failure the caller closes it.
    // host is the one fileh was opened from, or nullptr for a boot disk.
    virtual error_is_true mount(fnFile *fileh, const char *filename, uint32_t disksize,
                                disk_access_flags_t access_mode,
                                fujiHost *host = nullptr) = 0;

    virtual void unmount() = 0;

    virtual bool isMounted() const { return device_active && _media != nullptr; }
    // An empty drive can't be written
    bool isReadOnly() const { return _media == nullptr || _media->isReadOnly(); }
};

#endif /* FUJIDISKDRIVE_H */
