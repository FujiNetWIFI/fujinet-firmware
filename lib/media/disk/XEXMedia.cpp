#include "XEXMedia.h"

#include <algorithm>
#include <cstring>

#include "fnSystem.h"

constexpr const char *XEX_BOOTLOADER = "/picoboot.bin";

constexpr uint32_t XEX_BOOT_SECTORS = 3;
constexpr uint16_t XEX_BOOT_SECTOR_SIZE = 128;
constexpr uint16_t XEX_SECTOR_SIZE = 256;
constexpr uint32_t XEX_MIN_SECTORS = 720;

// Zero-based blocks; DOS 2 puts the VTOC in sector 360 and the directory after it.
constexpr uint32_t XEX_VTOC_BLOCK = 0x167;
constexpr uint32_t XEX_DIRECTORY_FIRST_BLOCK = 0x168;
constexpr uint32_t XEX_DIRECTORY_LAST_BLOCK = 0x16F;
constexpr uint32_t XEX_FIRST_PROGRAM_BLOCK = 0x170;

// PicoBoot reads 16-bit sector links: the next sector, then the bytes used.
struct XEXProgramSector
{
    uint8_t data[253];
    u16be_t nextSector;
    uint8_t byteCount;
} __attribute__((packed));
static_assert(sizeof(XEXProgramSector) == XEX_SECTOR_SIZE, "a program sector is one sector");

constexpr uint16_t XEX_PROGRAM_BYTES = sizeof(XEXProgramSector::data);

struct DOS2VTOC
{
    uint8_t dosCode;
    u16le_t totalSectors;
    u16le_t freeSectors;
    uint8_t unused[5];
    uint8_t bitmap[90];
} __attribute__((packed));
static_assert(sizeof(DOS2VTOC) == 100, "DOS2VTOC must be 100 bytes");

struct DOS2DirectoryEntry
{
    uint8_t flags;
    u16le_t sectorCount;
    u16le_t firstSector;
    char name[8];
    char extension[3];
} __attribute__((packed));
static_assert(sizeof(DOS2DirectoryEntry) == 16, "DOS2DirectoryEntry must be 16 bytes");

// In use, created by DOS 2, and PicoBoot's 16-bit sector links.
constexpr uint8_t XEX_DIRECTORY_FLAGS = 0x46;

uint16_t XEXMedia::blockSize(uint32_t block) const
{
    if (block >= _sectorCount)
        return 0;
    return block < XEX_BOOT_SECTORS ? XEX_BOOT_SECTOR_SIZE : XEX_SECTOR_SIZE;
}

uint16_t XEXMedia::programSectorCount() const
{
    return (_size + XEX_PROGRAM_BYTES - 1) / XEX_PROGRAM_BYTES;
}

error_is_true XEXMedia::attach()
{
    if (!matchExtension(_path, extensions).has_value())
        RETURN_ERROR_AS_TRUE();

    int loaderSize = fnSystem.load_firmware(XEX_BOOTLOADER, nullptr);
    if (loaderSize < 0 || loaderSize > XEX_BOOT_SECTORS * XEX_BOOT_SECTOR_SIZE)
        RETURN_ERROR_AS_TRUE();
    _bootloader.resize(loaderSize);
    if (fnSystem.load_firmware(XEX_BOOTLOADER, _bootloader.data()) != loaderSize)
        RETURN_ERROR_AS_TRUE();

    if (readSize().is_error())
        RETURN_ERROR_AS_TRUE();
    _sectorCount = std::max(XEX_FIRST_PROGRAM_BLOCK + 1 + programSectorCount(),
                            XEX_MIN_SECTORS);
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true XEXMedia::readBlock(uint32_t block, ByteBuffer &buffer)
{
    if (block >= _sectorCount)
        RETURN_ERROR_AS_TRUE();
    if (block < XEX_BOOT_SECTORS)
    {
        readBootBlock(block, buffer);
        RETURN_SUCCESS_AS_FALSE();
    }

    buffer.assign(XEX_SECTOR_SIZE, 0);
    if (block == XEX_VTOC_BLOCK)
        fillVTOC(buffer);
    else if (block >= XEX_DIRECTORY_FIRST_BLOCK && block <= XEX_DIRECTORY_LAST_BLOCK)
        fillDirectory(buffer);
    else
        return readProgramBlock(block, buffer);
    RETURN_SUCCESS_AS_FALSE();
}

void XEXMedia::readBootBlock(uint32_t block, ByteBuffer &buffer) const
{
    buffer.assign(XEX_BOOT_SECTOR_SIZE, 0);
    size_t offset = block * XEX_BOOT_SECTOR_SIZE;
    if (offset < _bootloader.size())
    {
        size_t count = std::min<size_t>(XEX_BOOT_SECTOR_SIZE, _bootloader.size() - offset);
        memcpy(buffer.data(), _bootloader.data() + offset, count);
    }

    // PicoBoot's first byte picks its sector size: 0x80 for 128 bytes, 0x00 for 256.
    if (block == 0 && buffer[0] == 0x80)
        buffer[0] = 0x00;
}

void XEXMedia::fillVTOC(ByteBuffer &buffer) const
{
    uint16_t programSectors = programSectorCount();
    uint16_t freeSectors = XEX_MIN_SECTORS - programSectors;

    DOS2VTOC *vtoc = reinterpret_cast<DOS2VTOC *>(buffer.data());
    vtoc->dosCode = 2;
    vtoc->totalSectors = XEX_MIN_SECTORS;
    vtoc->freeSectors = static_cast<uint8_t>(freeSectors);

    uint16_t remaining = programSectors;
    for (uint8_t &bits : vtoc->bitmap)
    {
        uint8_t value = 0;
        for (int bit = 0; bit < 8; bit++)
        {
            if (remaining--)
                value |= 1;
            value <<= 1;
        }
        bits = value;
    }
}

void XEXMedia::fillDirectory(ByteBuffer &buffer) const
{
    DOS2DirectoryEntry *entry = reinterpret_cast<DOS2DirectoryEntry *>(buffer.data());
    entry->flags = XEX_DIRECTORY_FLAGS;
    entry->sectorCount = programSectorCount();
    entry->firstSector = XEX_FIRST_PROGRAM_BLOCK + 1;
    memcpy(entry->name, "AUTORUN ", sizeof(entry->name));
    memcpy(entry->extension, "   ", sizeof(entry->extension));
}

error_is_true XEXMedia::readProgramBlock(uint32_t block, ByteBuffer &buffer)
{
    forgetPosition();
    if (block < XEX_FIRST_PROGRAM_BLOCK)
        RETURN_ERROR_AS_TRUE();
    uint32_t offset = (block - XEX_FIRST_PROGRAM_BLOCK) * XEX_PROGRAM_BYTES;
    if (fnio::fseek(_fileh, offset, SEEK_SET) != 0)
        RETURN_ERROR_AS_TRUE();

    XEXProgramSector *sector = reinterpret_cast<XEXProgramSector *>(buffer.data());
    size_t count = fnio::fread(sector->data, 1, XEX_PROGRAM_BYTES, _fileh);
    sector->byteCount = count;
    // A short sector ends the file.
    if (count == XEX_PROGRAM_BYTES)
        sector->nextSector = block + 2; // sectors count from one
    RETURN_SUCCESS_AS_FALSE();
}
