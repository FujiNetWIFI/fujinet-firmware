#ifndef _MEDIATYPE_ATR_
#define _MEDIATYPE_ATR_

#include <memory>

#include "diskType.h"

// Not included: media.h includes this file, and ATRMedia.h includes media.h.
class ATRMedia;

// Serves an ATRMedia to sioDisk until the drive takes BlockMedia itself.
class MediaTypeATR : public MediaType
{
private:
    std::unique_ptr<ATRMedia> _backingMedia;

public:
    MediaTypeATR();
    ~MediaTypeATR() override;

    error_is_true read(uint16_t sectornum, uint16_t *readcount) override;
    error_is_true write(uint16_t sectornum, bool verify) override;

    error_is_true format(uint16_t *responsesize) override;

    mediatype_t mount(fnFile *f, const char *filename, uint32_t disksize,
                      disk_access_flags_t access, fujiHost *host) override;
    void unmount() override;

    void status(uint8_t statusbuff[4]) override;

    static success_is_true create(fnFile *f, uint16_t sectorSize, uint16_t numSectors);
};


#endif // _MEDIATYPE_ATR_
