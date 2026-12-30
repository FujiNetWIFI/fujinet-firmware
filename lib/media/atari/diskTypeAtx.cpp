#ifdef BUILD_ATARI // temporary

#include "diskTypeAtx.h"
#include "disk/ATXMedia.h"

#define ATX_MAGIC_HEADER 0x41543858 // "AT8X"

MediaTypeATX::MediaTypeATX()
{
    // Disallow HSIO
    _allow_hsio = false;
}

MediaTypeATX::~MediaTypeATX() = default;

error_is_true MediaTypeATX::read(uint16_t /*sectornum*/, uint16_t *readcount)
{
    *readcount = 0;
    RETURN_ERROR_AS_TRUE();
}

void MediaTypeATX::status(uint8_t statusbuff[4])
{
    TrackGeometry geometry = _backingMedia->trackGeometry(0, 0);
    bool doubleDensity = geometry.sectorSize == DISK_BYTES_PER_SECTOR_DOUBLE;

    statusbuff[0] = DISK_DRIVE_STATUS_CLEAR;

    // Set the "drive running" bit only if we're emulating an 810
    if (geometry.encoding == TrackEncoding::FM)
        statusbuff[0] |= DISK_DRIVE_STATUS_MOTOR_RUNNING;

    if (doubleDensity)
        statusbuff[0] |= DISK_DRIVE_STATUS_DOUBLE_DENSITY;

    if (geometry.sectorCount == 26)
        statusbuff[0] |= DISK_DRIVE_STATUS_ENHANCED_DENSITY;

    // Set format timeout to the expected for XF551 only if this is a double-density disk
    statusbuff[2] = doubleDensity ? ATX_FORMAT_TIMEOUT_XF551 : ATX_FORMAT_TIMEOUT_810_1050;
}

bool MediaTypeATX::hasHeader(fnFile *file)
{
    u32be_t magic;
    return fnio::fseek(file, 0, SEEK_SET) == 0
        && fnio::fread(&magic, 1, sizeof(magic), file) == sizeof(magic)
        && magic == ATX_MAGIC_HEADER;
}

mediatype_t MediaTypeATX::mount(fnFile *f, const char *filename, uint32_t /*disksize*/,
                                disk_access_flags_t /*access*/, fujiHost * /*host*/)
{
    _disktype = MEDIATYPE_UNKNOWN;
    _backingMedia = Media::open<ATXMedia>(filename, f);
    if (_backingMedia == nullptr)
        return _disktype;

    _disk_num_sectors = _backingMedia->sectorCount();
    _disk_sector_size = _backingMedia->trackGeometry(0, 0).sectorSize;
    _disk_readonly = _backingMedia->isReadOnly();
    derive_percom_block(_disk_num_sectors);
    _disktype = MEDIATYPE_ATX;
    return _disktype;
}

void MediaTypeATX::unmount()
{
    _backingMedia.reset();
}

#endif /* BUILD_ATARI */
