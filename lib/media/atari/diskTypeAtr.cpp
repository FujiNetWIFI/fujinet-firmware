#ifdef BUILD_ATARI // temporary

#include "diskTypeAtr.h"
#include "disk/ATRMedia.h"

#include <memory.h>

#include "../../include/debug.h"

#include "utils.h"

#define ATR_MAGIC_HEADER 0x0296 // Sum of 'NICKATARI'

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

// Returns FALSE on error
success_is_true MediaTypeATR::create(fnFile *f, uint16_t sectorSize, uint16_t numSectors)
{
    Debug_print("ATR CREATE\r\n");

    bool validSize = sectorSize == 128 || sectorSize == 256 || sectorSize == 512;
    if (!validSize || numSectors < 3)
        RETURN_ERROR_AS_FALSE();

    struct
    {
        uint8_t magicL;
        uint8_t magicH;
        uint8_t filesizeL;
        uint8_t filesizeH;
        uint8_t secsizeL;
        uint8_t secsizeH;
        uint8_t filesizeHH;
        uint8_t res0;
        uint8_t res1;
        uint8_t res2;
        uint8_t res3;
        uint8_t res4;
        uint8_t res5;
        uint8_t res6;
        uint8_t res7;
        uint8_t flags;
    } atrHeader;

    memset(&atrHeader, 0, sizeof(atrHeader));

    uint32_t total_size = numSectors * sectorSize;
    // Adjust for first 3 sectors always being single-density (we lose 384 bytes)
    // we don't do this for 512 byte sectors
    if (sectorSize == 256)
        total_size -= 384; // 3 * 128

    uint32_t num_paragraphs = total_size / 16;

    // Write header
    atrHeader.magicL = LOBYTE_FROM_UINT16(ATR_MAGIC_HEADER);
    atrHeader.magicH = HIBYTE_FROM_UINT16(ATR_MAGIC_HEADER);

    atrHeader.filesizeL = LOBYTE_FROM_UINT16(num_paragraphs);
    atrHeader.filesizeH = HIBYTE_FROM_UINT16(num_paragraphs);
    atrHeader.filesizeHH = (num_paragraphs & 0xFF0000) >> 16;

    atrHeader.secsizeL = LOBYTE_FROM_UINT16(sectorSize);
    atrHeader.secsizeH = HIBYTE_FROM_UINT16(sectorSize);

    Debug_printf("Write header to ATR: sec_size=%d, sectors=%d, paragraphs=%lu, bytes=%lu\r\n",
                 sectorSize, numSectors, num_paragraphs, total_size);

    uint32_t offset = fnio::fwrite(&atrHeader, 1, sizeof(atrHeader), f);

    // Write first three 128 uint8_t sectors
    uint8_t blank[512] = {0};

    if (sectorSize < 512)
    {
        for (int i = 0; i < 3; i++)
        {
            size_t out = fnio::fwrite(blank, 1, 128, f);
            if (out != 128)
            {
                Debug_printf("Error writing sector %d\r\n", i);
                RETURN_ERROR_AS_FALSE();
            }
            offset += 128;
            numSectors--;
        }
    }

    // Write the rest of the sectors via sparse seek to the last sector
    offset += (numSectors * sectorSize) - sectorSize;
    fnio::fseek(f, offset, SEEK_SET);
    size_t out = fnio::fwrite(blank, 1, sectorSize, f);

    if (out != sectorSize)
    {
        Debug_println("Error writing last sector");
        RETURN_ERROR_AS_FALSE();
    }

    RETURN_SUCCESS_AS_TRUE();
}
#endif /* BUILD_ATARI */
