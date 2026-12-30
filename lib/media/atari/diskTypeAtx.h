#ifndef _MEDIATYPE_ATX_
#define _MEDIATYPE_ATX_

#include <memory>

#include "diskType.h"

#define ATX_FORMAT_TIMEOUT_810_1050 0xE0
#define ATX_FORMAT_TIMEOUT_XF551 0xFE

// Not included: media.h includes this file, and TrackMedia.h includes media.h.
class TrackMedia;

// Serves an ATXMedia to sioDisk until the drive takes TrackMedia itself.
class MediaTypeATX : public MediaType
{
private:
    std::unique_ptr<TrackMedia> _backingMedia;

public:
    MediaTypeATX();
    ~MediaTypeATX() override;

    // Never called: sioDisk reads the sectors from trackMedia().
    error_is_true read(uint16_t sectornum, uint16_t *readcount) override;
    TrackMedia &trackMedia() const { return *_backingMedia; }

    mediatype_t mount(fnFile *f, const char *filename, uint32_t disksize,
                      disk_access_flags_t access, fujiHost *host) override;
    void unmount() override;

    void status(uint8_t statusbuff[4]) override;

    static bool hasHeader(fnFile *file);
};

#endif // _MEDIATYPE_ATX_
