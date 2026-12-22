#include "CoCoDSK.h"

#include "fujiHost.h"

#include <algorithm>
#include <cstring>
#include <optional>

// The FNHS sector that lists the sectors a game keeps its high scores in.
struct HighScoreMarker
{
    char magic[4];
    uint8_t version;
    uint8_t rangeCount;
    struct
    {
        u16be_t start;
        u16be_t count;
    } __attribute__((packed)) ranges[COCO_DSK_HIGH_SCORE_RANGES];
} __attribute__((packed));

// A field the header is too short to hold keeps its default.
struct JVCHeader
{
    uint8_t sectorsPerTrack = COCO_DSK_SECTORS_TRACK;
    uint8_t sides = 1;
    uint8_t sectorSizeCode = 1;
    uint8_t firstSectorID = 1;
    uint8_t attributes = 0;
} __attribute__((packed));

constexpr uint8_t JVC_SECTOR_SIZE_256 = 1;
constexpr uint8_t JVC_TWO_SIDES = 2;
constexpr uint8_t JVC_BLANK_SAMPLES = 5;

// The start of an OS-9 disk's LSN 0.
struct OS9IdentificationSector
{
    u24be_t totalSectors;
} __attribute__((packed));

uint16_t CoCoDSK::cylinderCount() const
{
    return (blockCount() + COCO_DSK_SECTORS_TRACK - 1) / COCO_DSK_SECTORS_TRACK;
}

uint16_t CoCoDSK::blockSize(uint32_t block) const
{
    return block < blockCount() ? COCO_DSK_SECTOR_SIZE : 0;
}

error_is_true CoCoDSK::blockToOffset(uint32_t block, uint32_t &offset) const
{
    if (block >= blockCount())
        RETURN_ERROR_AS_TRUE();
    const uint32_t track = block / COCO_DSK_SECTORS_TRACK;
    const uint32_t sector = track * _trackStride * COCO_DSK_SECTORS_TRACK
                            + block % COCO_DSK_SECTORS_TRACK;
    offset = _headerSize + sector * COCO_DSK_SECTOR_SIZE;
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true CoCoDSK::attach()
{
    auto extension = matchExtension(_path, extensions);
    if (!extension.has_value() || readSize().is_error())
        RETURN_ERROR_AS_TRUE();
    // More leftover bytes than a JVC header holds are padding at the end.
    const size_t leftover = _size % COCO_DSK_SECTOR_SIZE;
    _headerSize = *extension == ".dsk" && leftover <= sizeof(JVCHeader) ? leftover : 0;
    JVCHeader header;
    if (blockCount() == 0 || readHeader(header).is_error())
        RETURN_ERROR_AS_TRUE();

    // A DriveWire DOS asks for track * 18 + sector, with no side.
    if (header.sides == JVC_TWO_SIDES && header.sectorsPerTrack == COCO_DSK_SECTORS_TRACK
        && blockCount() % (JVC_TWO_SIDES * COCO_DSK_SECTORS_TRACK) == 0 && !isOS9Disk()
        && sideOneIsBlank())
        _trackStride = JVC_TWO_SIDES;

    readHighScoreMarker();
    RETURN_SUCCESS_AS_FALSE();
}

// Sector n is n * 256 past the header only for 256-byte sectors with no attribute bytes.
error_is_true CoCoDSK::readHeader(JVCHeader &header)
{
    if (_headerSize == 0)
        RETURN_SUCCESS_AS_FALSE();

    const size_t count = std::min<size_t>(_headerSize, sizeof(header));
    forgetPosition();
    RETURN_ERROR_IF(fnio::fseek(_fileh, 0, SEEK_SET) != 0
                    || fnio::fread(&header, 1, count, _fileh) != count
                    || header.sectorSizeCode != JVC_SECTOR_SIZE_256 || header.attributes != 0);
}

// The image's own sector, not a served LSN.
error_is_true CoCoDSK::readImageSector(uint32_t sector, uint8_t *data)
{
    forgetPosition();
    RETURN_ERROR_IF(
        fnio::fseek(_fileh, _headerSize + sector * COCO_DSK_SECTOR_SIZE, SEEK_SET) != 0
        || fnio::fread(data, 1, COCO_DSK_SECTOR_SIZE, _fileh) != COCO_DSK_SECTOR_SIZE);
}

// OS-9 numbers both sides itself, so its disks are served whole.
bool CoCoDSK::isOS9Disk()
{
    uint8_t sector[COCO_DSK_SECTOR_SIZE];
    if (readImageSector(0, sector).is_error())
        return false;

    OS9IdentificationSector ident;
    memcpy(&ident, sector, sizeof(ident));
    return ident.totalSectors == blockCount();
}

// Blank is one fill byte: 00h, or FFh or E5h as a formatter leaves it. A sample is enough: a
// disk misjudged as blank was already unreadable to a DOS that numbers no sides.
bool CoCoDSK::sideOneIsBlank()
{
    const uint32_t tracks = blockCount() / (JVC_TWO_SIDES * COCO_DSK_SECTORS_TRACK);
    uint8_t sector[COCO_DSK_SECTOR_SIZE];
    std::optional<uint8_t> fill;

    for (uint8_t idx = 0; idx < JVC_BLANK_SAMPLES; idx++)
    {
        const uint32_t track = (tracks - 1) * idx / (JVC_BLANK_SAMPLES - 1);
        if (readImageSector((track * JVC_TWO_SIDES + 1) * COCO_DSK_SECTORS_TRACK, sector)
                .is_error())
            return false;
        if (!fill.has_value())
        {
            fill = sector[0];
            if (*fill != 0x00 && *fill != 0xFF && *fill != 0xE5)
                return false;
        }
        if (std::any_of(sector, sector + COCO_DSK_SECTOR_SIZE,
                        [&fill](uint8_t byte) { return byte != *fill; }))
            return false;
    }
    return true;
}

void CoCoDSK::readHighScoreMarker()
{
    _highScoreRangeCount = 0;

    ByteBuffer sector;
    if (readBlock(COCO_DSK_HIGH_SCORE_BLOCK, sector).is_error())
        return;

    HighScoreMarker marker;
    memcpy(&marker, sector.data(), sizeof(marker));
    if (memcmp(marker.magic, "FNHS", 4) != 0 || marker.version != 1)
        return;

    _highScoreRangeCount = std::min(marker.rangeCount, COCO_DSK_HIGH_SCORE_RANGES);
    for (uint8_t idx = 0; idx < _highScoreRangeCount; idx++)
        _highScoreRanges[idx] = {marker.ranges[idx].start, marker.ranges[idx].count};
}

bool CoCoDSK::isHighScoreBlock(uint32_t block) const
{
    for (uint8_t idx = 0; idx < _highScoreRangeCount; idx++)
        if (block >= _highScoreRanges[idx].start
            && block < (uint32_t)_highScoreRanges[idx].start + _highScoreRanges[idx].count)
            return true;
    return false;
}

error_is_true CoCoDSK::writeBlock(uint32_t block, const ByteBuffer &buffer)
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
