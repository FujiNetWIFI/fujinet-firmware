#ifndef MSXDISKIMAGE_H
#define MSXDISKIMAGE_H

#include <cstdint>

#include "media.h"

class FileSystem;

// Makes an MSX-DOS-format FAT12 floppy image: 360K (1DD) or 720K (2DD) with the
// system files of a DOS in the root directory. The boot sector and system files
// are read from the root directory of a FileSystem, one file at a time. The
// boot sector's BPB is always written because the rs232 bus can't format a
// disk, and RawDisk::geometryFromBootSector needs it to see 1DD as 80x1x9
// rather than a 40x2 PC floppy.
class MSXDiskImage
{
public:
    static constexpr uint16_t SECTOR_SIZE = 512;
    static constexpr uint16_t BLOCKS_360K = 720;
    static constexpr uint16_t BLOCKS_720K = 1440;

    // The values match fujinet-lib's NEW_DISK_TYPE_MSX_*.
    enum class DOS : uint8_t
    {
        NONE = 0,
        MSXDOS1 = 1,
        NEXTOR = 2,
    };

    // Formats with a random serial and the current time.
    static success_is_true create(fnFile *fileh, uint32_t numBlocks, DOS dos,
                                  FileSystem &templates);

    // Reads the boot sector and system files from templates' root directory.
    static success_is_true create(fnFile *fileh, uint32_t numBlocks, DOS dos,
                                  FileSystem &templates, uint32_t volumeSerial,
                                  uint16_t dosDate, uint16_t dosTime);
};

#endif
