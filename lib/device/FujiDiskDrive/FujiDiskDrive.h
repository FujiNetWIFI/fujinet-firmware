#ifndef FUJIDISKDRIVE_H
#define FUJIDISKDRIVE_H

#include "bus.h"
#include "media.h"
#include "disk/BlockMedia.h"
#include "disk/TrackMedia.h"
#include "../../fuji/diskAccess.h"

enum mediatype_t : uint8_t;
class fujiHost;

// The contract every bus's disk drive implements; the authority on what it has mounted.
class FujiDiskDrive : public DiskDriveBase
{
protected:
    std::unique_ptr<DiskDriveMedia> _media;

public:
    using DiskDriveBase::DiskDriveBase;
    virtual ~FujiDiskDrive() = default;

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
