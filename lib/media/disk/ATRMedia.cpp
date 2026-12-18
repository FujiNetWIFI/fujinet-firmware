#include "ATRMedia.h"

#include "fujiHost.h"

constexpr uint16_t ATR_MAGIC = 0x0296; // the sum of "NICKATARI"

struct ATRHeader
{
    u16le_t magic;
    u16le_t paragraphs;
    u16le_t sectorSize;
    uint8_t paragraphsHigh;
    uint8_t reserved[5];
    // FujiNet's high-score marker: the sector count plus one, then the first sector.
    uint8_t highScoreCount;
    u16le_t highScoreFirst;
    uint8_t flags;
} __attribute__((packed));
static_assert(sizeof(ATRHeader) == ATR_HEADER_SIZE, "ATRHeader must be 16 bytes");

struct ATRLayout
{
    uint32_t sectorCount;
    uint16_t sectorSize; // 0 matches any
    uint16_t cylinders;
    uint8_t sides;
    uint8_t sectorsPerTrack;
    TrackEncoding encoding;
};

// The drives an image of each size was made for; the first match wins.
// Any other size is a flat image.
static constexpr ATRLayout ATR_LAYOUTS[] = {
    {720, 128, 40, 1, 18, TrackEncoding::FM},   // 810
    {1040, 128, 40, 1, 26, TrackEncoding::MFM}, // 1050 enhanced density
    {720, 256, 40, 1, 18, TrackEncoding::MFM},  // 5.25" SS/DD
    {1440, 128, 40, 2, 18, TrackEncoding::FM},  // 5.25" DS/SD
    {1440, 0, 40, 2, 18, TrackEncoding::MFM},   // 5.25" DS/DD
    {2880, 128, 80, 2, 18, TrackEncoding::FM},  // 5.25" DS/QD, single density
    {2880, 0, 80, 2, 18, TrackEncoding::MFM},   // 5.25" DS/QD
    {2002, 128, 77, 1, 26, TrackEncoding::FM},  // 8" SS/SD
    {2002, 256, 77, 1, 26, TrackEncoding::MFM}, // 8" SS/DD
    {4004, 128, 77, 2, 26, TrackEncoding::FM},  // 8" DS/SD
    {4004, 256, 77, 2, 26, TrackEncoding::MFM}, // 8" DS/DD
    {5760, 0, 80, 2, 36, TrackEncoding::MFM},   // 3.5" HD
};

static bool validSectorSize(uint16_t sectorSize)
{
    return sectorSize == 128 || sectorSize == 256 || sectorSize == 512;
}

// The bytes of sector data: on a 256-byte disk the boot sectors are short.
static uint32_t dataSize(uint16_t sectorSize, uint32_t sectorCount)
{
    if (sectorSize != 256)
        return sectorCount * sectorSize;
    if (sectorCount <= ATR_BOOT_SECTORS)
        return sectorCount * ATR_BOOT_SECTOR_SIZE;
    return ATR_BOOT_SECTORS * ATR_BOOT_SECTOR_SIZE
        + (sectorCount - ATR_BOOT_SECTORS) * sectorSize;
}

uint8_t ATRMedia::sideCount() const
{
    return _layout != nullptr ? _layout->sides : 1;
}

uint16_t ATRMedia::cylinderCount() const
{
    return _layout != nullptr ? _layout->cylinders : 1;
}

TrackGeometry ATRMedia::trackGeometry(uint16_t cylinder, uint8_t side) const
{
    if (_layout == nullptr || cylinder >= _layout->cylinders || side >= _layout->sides)
        return {0, 0};
    return {_layout->sectorsPerTrack, _sectorSize, _layout->encoding};
}

uint16_t ATRMedia::blockSize(uint32_t block) const
{
    if (block >= _sectorCount)
        return 0;
    if (_sectorSize == 256 && block < ATR_BOOT_SECTORS)
        return ATR_BOOT_SECTOR_SIZE;
    return _sectorSize;
}

error_is_true ATRMedia::blockToOffset(uint32_t block, uint32_t &offset) const
{
    if (block >= _sectorCount)
        RETURN_ERROR_AS_TRUE();
    offset = ATR_HEADER_SIZE + dataSize(_sectorSize, block);
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true ATRMedia::attach()
{
    ATRHeader header;
    if (fnio::fseek(_fileh, 0, SEEK_SET) != 0
        || fnio::fread(&header, 1, sizeof(header), _fileh) != sizeof(header))
        RETURN_ERROR_AS_TRUE();
    if (header.magic != ATR_MAGIC || !validSectorSize(header.sectorSize))
        RETURN_ERROR_AS_TRUE();

    _sectorSize = header.sectorSize;
    uint32_t paragraphs = header.paragraphs;
    paragraphs |= static_cast<uint32_t>(header.paragraphsHigh) << 16;
    uint32_t bytes = paragraphs * 16;
    uint32_t bootBytes = ATR_BOOT_SECTORS * ATR_BOOT_SECTOR_SIZE;
    if (_sectorSize == 256 && bytes >= bootBytes)
        _sectorCount = ATR_BOOT_SECTORS + (bytes - bootBytes) / _sectorSize;
    else
        _sectorCount = bytes / _sectorSize;
    if (_sectorCount == 0)
        RETURN_ERROR_AS_TRUE();

    for (const ATRLayout &layout : ATR_LAYOUTS)
    {
        if (layout.sectorCount == _sectorCount
            && (layout.sectorSize == 0 || layout.sectorSize == _sectorSize))
        {
            _layout = &layout;
            break;
        }
    }

    if (header.highScoreFirst != 0 && header.highScoreCount > 1)
    {
        _highScoreFirst = header.highScoreFirst - 1;
        _highScoreCount = header.highScoreCount - 1;
    }
    RETURN_SUCCESS_AS_FALSE();
}

bool ATRMedia::isHighScoreBlock(uint32_t block) const
{
    return block >= _highScoreFirst && block < _highScoreFirst + _highScoreCount;
}

error_is_true ATRMedia::writeBlock(uint32_t block, const ByteBuffer &buffer)
{
    if (!_readOnly)
        return BlockMedia::writeBlock(block, buffer);

    uint32_t offset;
    if (_host == nullptr || !isHighScoreBlock(block) || buffer.size() != blockSize(block)
        || blockToOffset(block, offset).is_error())
        RETURN_ERROR_AS_TRUE();

    fnFile *writable = _host->fnfile_open(_path.c_str(), nullptr, 0, "rb+");
    if (writable == nullptr)
        RETURN_ERROR_AS_TRUE();

    error_is_true result(fnio::fseek(writable, offset, SEEK_SET) != 0
                         || fnio::fwrite(buffer.data(), 1, buffer.size(), writable)
                             != buffer.size());
    fnio::fclose(writable);

    // The write went through another handle, so this one's cache and position are stale.
    fnio::finvalidate_cache(_fileh);
    forgetPosition();
    return result;
}

success_is_true ATRMedia::create(fnFile *file, uint16_t sectorSize, uint16_t numSectors)
{
    if (!validSectorSize(sectorSize) || numSectors < ATR_BOOT_SECTORS)
        RETURN_ERROR_AS_FALSE();

    uint32_t bytes = dataSize(sectorSize, numSectors);
    ATRHeader header = {};
    uint32_t paragraphs = bytes / 16;
    header.magic = ATR_MAGIC;
    header.paragraphs = static_cast<uint16_t>(paragraphs);
    header.paragraphsHigh = static_cast<uint8_t>(paragraphs >> 16);
    header.sectorSize = sectorSize;
    if (fnio::fwrite(&header, 1, sizeof(header), file) != sizeof(header))
        RETURN_ERROR_AS_FALSE();

    // Seeking past the end of a file on an SD card doesn't clear the space it adds,
    // so without this the computer could boot old data.
    uint8_t blank[512] = {};
    size_t bootSectorSize = dataSize(sectorSize, 1);
    for (uint8_t sector = 0; sector < ATR_BOOT_SECTORS; sector++)
        if (fnio::fwrite(blank, 1, bootSectorSize, file) != bootSectorSize)
            RETURN_ERROR_AS_FALSE();

    if (fnio::fseek(file, ATR_HEADER_SIZE + bytes - sectorSize, SEEK_SET) != 0
        || fnio::fwrite(blank, 1, sectorSize, file) != sectorSize)
        RETURN_ERROR_AS_FALSE();

    RETURN_SUCCESS_AS_TRUE();
}
