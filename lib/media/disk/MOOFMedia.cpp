#include "MOOFMedia.h"

#include <cstring>

constexpr uint32_t MOOF_BLOCK_SIZE = 512;
// The chunks before TRKS are at fixed places.
constexpr uint32_t MOOF_INFO_OFFSET = 20;
constexpr uint32_t MOOF_TMAP_OFFSET = 88;
constexpr uint32_t MOOF_TRKS_OFFSET = 256;
// A MOOF numbers its tracks cylinder * 2 + side.
constexpr uint8_t MOOF_CYLINDERS = FLUX_MAX_TRACKS / FLUX_MAX_SIDES;

enum class MOOFDiskType : uint8_t
{
    SSDD_GCR = 1,
    DSDD_GCR = 2,
    DSHD_MFM = 3,
};

struct MOOFHeader
{
    char signature[4];
    uint8_t binaryCheck[4];
} __attribute__((packed));

struct MOOFInfo
{
    uint8_t version;
    MOOFDiskType diskType;
    uint8_t writeProtected;
    uint8_t synchronized;
    uint8_t bitTiming;
} __attribute__((packed));

struct MOOFTrackEntry
{
    u16le_t startBlock;
    u16le_t blockCount;
    u32le_t bitCount;
} __attribute__((packed));
static_assert(sizeof(MOOFTrackEntry) == 8, "a MOOF track entry is 8 bytes");

error_is_true MOOFMedia::readAt(uint32_t offset, void *buffer, size_t length)
{
    RETURN_ERROR_IF(fnio::fseek(_fileh, offset, SEEK_SET) != 0
                    || fnio::fread(buffer, 1, length, _fileh) != length);
}

error_is_true MOOFMedia::readInfo()
{
    MOOFInfo info;
    if (readAt(MOOF_INFO_OFFSET, &info, sizeof(info)).is_error())
        RETURN_ERROR_AS_TRUE();

    // The drive reads only GCR
    if (info.diskType == MOOFDiskType::SSDD_GCR)
        _sides = 1;
    else if (info.diskType == MOOFDiskType::DSDD_GCR)
        _sides = 2;
    else
        RETURN_ERROR_AS_TRUE();

    if (info.bitTiming != 0)
        _bitTiming = info.bitTiming;
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true MOOFMedia::loadTrack(uint8_t index)
{
    MOOFTrackEntry entry;
    if (readAt(MOOF_TRKS_OFFSET + index * sizeof(entry), &entry, sizeof(entry)).is_error())
        RETURN_ERROR_AS_TRUE();

    uint32_t bitCount = entry.bitCount;
    uint32_t byteCount = (bitCount + 7) / 8;
    if (bitCount == 0 || byteCount > entry.blockCount * MOOF_BLOCK_SIZE)
        RETURN_ERROR_AS_TRUE();
    if (allocateTrack(index, byteCount).is_error())
        RETURN_ERROR_AS_TRUE();
    _tracks[index].bitCount = bitCount;
    return readAt(entry.startBlock * MOOF_BLOCK_SIZE, _tracks[index].bits, byteCount);
}

error_is_true MOOFMedia::attach()
{
    constexpr uint8_t BINARY_CHECK[4] = {0xff, 0x0a, 0x0d, 0x0a};
    MOOFHeader header;
    if (readAt(0, &header, sizeof(header)).is_error()
        || memcmp(header.signature, "MOOF", sizeof(header.signature)) != 0
        || memcmp(header.binaryCheck, BINARY_CHECK, sizeof(BINARY_CHECK)) != 0
        || readInfo().is_error())
        RETURN_ERROR_AS_TRUE();

    std::array<uint8_t, FLUX_MAX_TRACKS> map;
    if (readAt(MOOF_TMAP_OFFSET, map.data(), map.size()).is_error())
        RETURN_ERROR_AS_TRUE();

    for (uint8_t cylinder = 0; cylinder < MOOF_CYLINDERS; cylinder++)
    {
        for (uint8_t side = 0; side < _sides; side++)
        {
            uint8_t index = map[cylinder * FLUX_MAX_SIDES + side];
            if (index == NO_TRACK)
                continue;
            if (index >= FLUX_MAX_TRACKS)
                RETURN_ERROR_AS_TRUE();
            if (_tracks[index].bits == nullptr && loadTrack(index).is_error())
                RETURN_ERROR_AS_TRUE();
            _trackMap[side][cylinder] = index;
            _cylinders = cylinder + 1;
        }
    }
    RETURN_SUCCESS_AS_FALSE();
}
