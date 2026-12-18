#ifdef BUILD_ATARI // temporary

#include "diskTypeAtr.h"
#include "disk/ATRMedia.h"

#include <memory.h>

#include "../../include/debug.h"

MediaTypeATR::MediaTypeATR() = default;
MediaTypeATR::~MediaTypeATR() = default;

error_is_true MediaTypeATR::read(uint16_t sectornum, uint16_t *readcount)
{
    *readcount = 0;
    memset(_disk_sectorbuff, 0, sizeof(_disk_sectorbuff));
    if (sectornum == 0 || sectornum > _disk_num_sectors)
        RETURN_ERROR_AS_TRUE();

    *readcount = sector_size(sectornum);
    ByteBuffer sector;
    if (_backingMedia->readBlock(sectornum - 1, sector).is_error())
        RETURN_ERROR_AS_TRUE();
    memcpy(_disk_sectorbuff, sector.data(), sector.size());
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true MediaTypeATR::write(uint16_t sectornum, bool /*verify*/)
{
    if (sectornum == 0)
        RETURN_ERROR_AS_TRUE();
    ByteBuffer sector(_disk_sectorbuff, _disk_sectorbuff + sector_size(sectornum));
    return _backingMedia->writeBlock(sectornum - 1, sector);
}

void MediaTypeATR::status(uint8_t statusbuff[4])
{
    statusbuff[0] = DISK_DRIVE_STATUS_CLEAR;

    if (_percomBlock.sectors_per_track == 26)
        statusbuff[0] |= DISK_DRIVE_STATUS_ENHANCED_DENSITY;
    else if (_disk_sector_size > 128)
        statusbuff[0] |= DISK_DRIVE_STATUS_DOUBLE_DENSITY;

    if (_percomBlock.num_sides == 1)
        statusbuff[0] |= DISK_DRIVE_STATUS_DOUBLE_SIDED;



    statusbuff[1] = ~_disk_controller_status; // Negate the controller status
}

/*
    From Altirra manual:
    The format command formats a disk, writing 40 tracks and then verifying all sectors.
    All sectors are filleded with the data byte $00. On completion, the drive returns
    a sector-sized buffer containing a list of 16-bit bad sector numbers terminated by $FFFF.
*/
// Returns TRUE if an error condition occurred
error_is_true MediaTypeATR::format(uint16_t *responsesize)
{
    Debug_print("ATR FORMAT\r\n");

    // Populate an empty bad sector map
    memset(_disk_sectorbuff, 0, sizeof(_disk_sectorbuff));
    _disk_sectorbuff[0] = 0xFF;
    _disk_sectorbuff[1] = 0xFF;

    *responsesize = _disk_sector_size;

    RETURN_ERROR_IF(_disk_readonly);
}

mediatype_t MediaTypeATR::mount(fnFile *f, const char *filename, uint32_t /*disksize*/,
                               disk_access_flags_t access, fujiHost *host)
{
    _disktype = MEDIATYPE_UNKNOWN;
    bool readOnly = !(access & DISK_ACCESS_MODE_WRITE);
    _backingMedia = Media::open<ATRMedia>(filename, f, host, readOnly);
    if (_backingMedia == nullptr)
        return _disktype;

    _disk_num_sectors = _backingMedia->blockCount();
    TrackGeometry track = _backingMedia->trackGeometry(0, 0);
    if (track.sectorSize != 0)
        _disk_sector_size = track.sectorSize;
    else
        _disk_sector_size = _backingMedia->blockSize(_disk_num_sectors - 1);
    _disk_readonly = _backingMedia->isReadOnly();
    derive_percom_block(_disk_num_sectors);
    _disktype = MEDIATYPE_ATR;
    return _disktype;
}

void MediaTypeATR::unmount()
{
    _backingMedia.reset();
}

success_is_true MediaTypeATR::create(fnFile *f, uint16_t sectorSize, uint16_t numSectors)
{
    return ATRMedia::create(f, sectorSize, numSectors);
}
#endif /* BUILD_ATARI */
