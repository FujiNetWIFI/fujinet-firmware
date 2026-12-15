#ifndef _MEDIATYPE_XEX_
#define _MEDIATYPE_XEX_

#include <memory>

#include "diskType.h"

// Not included: media.h includes this file, and XEXMedia.h includes media.h.
class XEXMedia;

// Serves XEXMedia to sioDisk until the drive takes BlockMedia itself.
class MediaTypeXEX : public MediaType
{
private:
    std::unique_ptr<XEXMedia> _backingMedia;

public:
    MediaTypeXEX();
    ~MediaTypeXEX() override;

    error_is_true read(uint16_t sectornum, uint16_t *readcount) override;

    mediatype_t mount(fnFile *f, const char *filename, uint32_t disksize,
                      disk_access_flags_t access, fujiHost *host) override;
    void unmount() override;

    void status(uint8_t statusbuff[4]) override;
};

#endif // _MEDIATYPE_XEX_
