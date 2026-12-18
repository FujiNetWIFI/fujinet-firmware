#ifdef BUILD_ATARI // temporary

#include "diskType.h"

#include <string.h>

#include "../../include/debug.h"

#include "utils.h"


#define DENSITY_FM 0
#define DENSITY_MFM 4

#define SIDES_SS 0
#define SIDES_DS 1

// Returns sector size taking into account that the first 3 sectors are always 128-byte
// SectorNum is 1-based
uint16_t MediaType::sector_size(uint16_t sectornum)
{
    if (_disk_sector_size == 512)
        return 512;
    else
        return sectornum <= 3 ? 128 : _disk_sector_size;
}

// Default WRITE is not implemented
error_is_true MediaType::write(uint16_t sectornum, bool verify)
{
    Debug_print("DISK WRITE NOT IMPLEMENTED\r\n");
    RETURN_ERROR_AS_TRUE();
}

// Default FORMAT is not implemented
error_is_true MediaType::format(uint16_t *responsesize)
{
    Debug_print("DISK FORMAT NOT IMPLEMENTED\r\n");

    // sioDisk sends this list of bad sectors even on error; $FFFF ends it.
    memset(_disk_sectorbuff, 0, sizeof(_disk_sectorbuff));
    _disk_sectorbuff[0] = 0xFF;
    _disk_sectorbuff[1] = 0xFF;

    *responsesize = _disk_sector_size;

    RETURN_ERROR_AS_TRUE();
}

// Update PERCOM block from the total # of sectors
void MediaType::derive_percom_block(uint16_t numSectors)
{
    // Start with 40T/1S 720 sectors, sector size passed in
    _percomBlock.num_tracks = 40;
    _percomBlock.step_rate = 1;
    _percomBlock.sectors_per_track = 18;
    _percomBlock.num_sides = SIDES_SS;
    _percomBlock.density = DENSITY_FM;
    _percomBlock.sector_size = _disk_sector_size;
    _percomBlock.drive_present = 255;
    _percomBlock.reserved1 = 0;
    _percomBlock.reserved2 = 0;
    _percomBlock.reserved3 = 0;

    if (numSectors == 1040 && _disk_sector_size == 128) // 5.25" 1050 density
    {
        _percomBlock.sectors_per_track = 26;
        _percomBlock.density = DENSITY_MFM;
    }
    else if (numSectors == 720 && _disk_sector_size == 128) // 5.25" SS/SD
    {
        // The defaults above
    }
    else if (numSectors == 720 && _disk_sector_size == 256) // 5.25" SS/DD
    {
        _percomBlock.density = DENSITY_MFM;
    }
    else if (numSectors == 1440) // 5.25" DS/DD, or DS/SD at 128 bytes
    {
        _percomBlock.num_sides = SIDES_DS;
        if (_disk_sector_size != 128)
            _percomBlock.density = DENSITY_MFM;
    }
    else if (numSectors == 2880) // 5.25" DS/QD
    {
        _percomBlock.num_sides = SIDES_DS;
        _percomBlock.num_tracks = 80;
        if (_disk_sector_size != 128)
            _percomBlock.density = DENSITY_MFM;
    }
    else if (numSectors == 2002 && _disk_sector_size == 128) // SS/SD 8"
    {
        _percomBlock.num_tracks = 77;
    }
    else if (numSectors == 2002 && _disk_sector_size == 256) // SS/DD 8"
    {
        _percomBlock.num_tracks = 77;
        _percomBlock.density = DENSITY_MFM;
    }
    else if (numSectors == 4004 && _disk_sector_size == 128) // DS/SD 8"
    {
        _percomBlock.num_tracks = 77;
    }
    else if (numSectors == 4004 && _disk_sector_size == 256) // DS/DD 8"
    {
        _percomBlock.num_sides = SIDES_DS;
        _percomBlock.num_tracks = 77;
        _percomBlock.density = DENSITY_MFM;
    }
    else if (numSectors == 5760) // 1.44MB 3.5" High Density
    {
        _percomBlock.num_sides = SIDES_DS;
        _percomBlock.num_tracks = 80;
        _percomBlock.sectors_per_track = 36;
        _percomBlock.density = DENSITY_MFM;
    }
    else
    {
        setOneLongTrack(numSectors);
    }

#ifdef VERBOSE_DISK
    dump_percom_block();
#endif
}

void MediaType::setOneLongTrack(uint16_t numSectors)
{
    _percomBlock.num_tracks = 1;
    _percomBlock.sectors_per_track = numSectors;
    _percomBlock.num_sides = SIDES_SS;
    _percomBlock.density = DENSITY_FM;
}

// Dump PERCOM block
void MediaType::dump_percom_block()
{
#ifdef VERBOSE_DISK
    Debug_printf("Percom Block Dump\r\n");
    Debug_printf("-----------------\r\n");
    Debug_printf("Num Tracks: %d\r\n", _percomBlock.num_tracks);
    Debug_printf("Step Rate: %d\r\n", _percomBlock.step_rate);
    Debug_printf("Sectors per Track: %d\r\n", (_percomBlock.sectors_per_trackH * 256 + _percomBlock.sectors_per_trackL));
    Debug_printf("Num Sides: %d\r\n", _percomBlock.num_sides);
    Debug_printf("Density: %d\r\n", _percomBlock.density);
    Debug_printf("Sector Size: %d\r\n", (_percomBlock.sector_sizeH * 256 + _percomBlock.sector_sizeL));
    Debug_printf("Drive Present: %d\r\n", _percomBlock.drive_present);
    Debug_printf("Reserved1: %d\r\n", _percomBlock.reserved1);
    Debug_printf("Reserved2: %d\r\n", _percomBlock.reserved2);
    Debug_printf("Reserved3: %d\r\n", _percomBlock.reserved3);
#endif
}

void MediaType::unmount()
{
    if (_disk_fileh != nullptr)
    {
        fnio::fclose(_disk_fileh);
        _disk_fileh = nullptr;
    }
}

mediatype_t MediaType::discover_mediatype(const char *filename)
{
    int l = strlen(filename);
    if (l > 4 && filename[l - 4] == '.')
    {
        // Check the last 3 characters of the string
        const char *ext = filename + l - 3;
        if (strcasecmp(ext, "XEX") == 0)
        {
            return MEDIATYPE_XEX;
        }
        else if (strcasecmp(ext, "COM") == 0)
        {
            return MEDIATYPE_XEX;
        }
        else if (strcasecmp(ext, "BIN") == 0)
        {
            return MEDIATYPE_XEX;
        }
        else if (strcasecmp(ext, "ATR") == 0)
        {
            return MEDIATYPE_ATR;
        }
        else if (strcasecmp(ext, "ATX") == 0)
        {
            return MEDIATYPE_ATX;
        }
        else if (strcasecmp(ext, "CAS") == 0)
        {
            return MEDIATYPE_CAS;
        }
        else if (strcasecmp(ext, "WAV") == 0)
        {
            return MEDIATYPE_WAV;
        }
    }
    return MEDIATYPE_UNKNOWN;
}

MediaType::~MediaType()
{
    unmount();
}

#endif /* BUILD_ATARI */
