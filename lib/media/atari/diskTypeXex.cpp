#ifdef BUILD_ATARI

#include "diskTypeXex.h"
#include "disk/XEXMedia.h"

#include <cstring>

MediaTypeXEX::MediaTypeXEX() = default;
MediaTypeXEX::~MediaTypeXEX() = default;

error_is_true MediaTypeXEX::read(uint16_t sectornum, uint16_t *readcount)
{
    *readcount = 0;
    memset(_disk_sectorbuff, 0, sizeof(_disk_sectorbuff));
    if (sectornum == 0)
        RETURN_ERROR_AS_TRUE();

    *readcount = _backingMedia->blockSize(sectornum - 1);
    ByteBuffer sector;
    if (_backingMedia->readBlock(sectornum - 1, sector).is_error())
        RETURN_ERROR_AS_TRUE();
    memcpy(_disk_sectorbuff, sector.data(), sector.size());
    RETURN_SUCCESS_AS_FALSE();
}

void MediaTypeXEX::status(uint8_t statusbuff[4])
{
    statusbuff[0] = DISK_DRIVE_STATUS_DOUBLE_DENSITY;
}

mediatype_t MediaTypeXEX::mount(fnFile *f, const char *filename, uint32_t /*disksize*/,
                                disk_access_flags_t /*access*/, fujiHost * /*host*/)
{
    _disktype = MEDIATYPE_UNKNOWN;
    _backingMedia = Media::open<XEXMedia>(filename, f);
    if (_backingMedia == nullptr)
        return _disktype;

    _disk_num_sectors = _backingMedia->blockCount();
    _disk_sector_size = _backingMedia->blockSize(_disk_num_sectors - 1);
    derive_percom_block(_disk_num_sectors);
    // Past 720 the count is only how long the program is, not the size of a real disk.
    if (_disk_num_sectors > 720)
        setOneLongTrack(_disk_num_sectors);
    _disktype = MEDIATYPE_XEX;
    return _disktype;
}

void MediaTypeXEX::unmount()
{
    _backingMedia.reset();
}

#endif /* BUILD_ATARI */
