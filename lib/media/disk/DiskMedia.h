#ifndef _DISK_MEDIA_
#define _DISK_MEDIA_

#include <cstdint>

#include "media.h"
#include "TrackGeometry.h"

class DiskMedia : public Media
{
public:
    DiskMedia(const std::string &path, fnFile *handle) : Media(path, handle) {}

    virtual uint8_t sideCount() const = 0;
    virtual uint16_t cylinderCount() const = 0;

    // Defaults to no sectors, for an image that doesn't describe its tracks.
    virtual TrackGeometry trackGeometry(uint16_t /*cylinder*/, uint8_t /*side*/) const
    {
        return {0, 0};
    }

protected:
    size_t _size = 0;

    // Sets _size from the file; an error if the length can't be read.
    error_is_true readSize();
};

#endif // _DISK_MEDIA_
