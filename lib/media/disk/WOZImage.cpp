#include "WOZImage.h"

#include <cstring>

// The longest track the drive's buffer holds, which is a WOZ1 track.
constexpr uint32_t WOZ_TRACK_BYTES = 6646;
constexpr uint32_t WOZ_BLOCK_SIZE = 512;
// The chunks before TRKS are at fixed places.
constexpr uint32_t WOZ2_BIT_TIMING_OFFSET = 59;
constexpr uint32_t WOZ_TMAP_OFFSET = 88;
constexpr uint32_t WOZ_TRKS_OFFSET = 256;

struct WOZHeader
{
    char signature[3];
    char version;
    uint8_t binaryCheck[4];
} __attribute__((packed));

// What follows the bits in each WOZ1 track record.
struct WOZ1TrackLengths
{
    u16le_t bytesUsed;
    u16le_t bitCount;
} __attribute__((packed));
constexpr uint32_t WOZ1_RECORD_SIZE = 6656;

struct WOZ2TrackEntry
{
    u16le_t startBlock;
    u16le_t blockCount;
    u32le_t bitCount;
} __attribute__((packed));
static_assert(sizeof(WOZ2TrackEntry) == 8, "a WOZ2 track entry is 8 bytes");

error_is_true WOZImage::readAt(uint32_t offset, void *buffer, size_t length)
{
    RETURN_ERROR_IF(fnio::fseek(_fileh, offset, SEEK_SET) != 0
                    || fnio::fread(buffer, 1, length, _fileh) != length);
}

error_is_true WOZImage::loadBits(uint8_t index, uint32_t offset, uint32_t byteCount,
                                 uint32_t bitCount)
{
    if (byteCount == 0 || bitCount == 0)
        RETURN_SUCCESS_AS_FALSE(); // a blank track
    if (allocateTrack(index, byteCount).is_error())
        RETURN_ERROR_AS_TRUE();
    _tracks[index].bitCount = bitCount;
    return readAt(offset, _tracks[index].bits, byteCount);
}

error_is_true WOZImage::loadWOZ1Track(uint8_t index)
{
    uint32_t record = WOZ_TRKS_OFFSET + index * WOZ1_RECORD_SIZE;
    WOZ1TrackLengths lengths;
    if (readAt(record + WOZ_TRACK_BYTES, &lengths, sizeof(lengths)).is_error()
        || lengths.bitCount == 0 || lengths.bytesUsed > WOZ_TRACK_BYTES
        || lengths.bitCount > lengths.bytesUsed * 8)
        RETURN_ERROR_AS_TRUE();
    return loadBits(index, record, lengths.bytesUsed, lengths.bitCount);
}

error_is_true WOZImage::loadWOZ2Track(uint8_t index)
{
    WOZ2TrackEntry entry;
    if (readAt(WOZ_TRKS_OFFSET + index * sizeof(entry), &entry, sizeof(entry)).is_error()
        || entry.blockCount == 0 || entry.bitCount > WOZ_TRACK_BYTES * 8)
        RETURN_ERROR_AS_TRUE();
    return loadBits(index, entry.startBlock * WOZ_BLOCK_SIZE, (entry.bitCount + 7) / 8,
                    entry.bitCount);
}

error_is_true WOZImage::attach()
{
    constexpr uint8_t BINARY_CHECK[4] = {0xff, 0x0a, 0x0d, 0x0a};
    WOZHeader header;
    if (readSize().is_error() || readAt(0, &header, sizeof(header)).is_error()
        || memcmp(header.signature, "WOZ", sizeof(header.signature)) != 0
        || memcmp(header.binaryCheck, BINARY_CHECK, sizeof(BINARY_CHECK)) != 0
        || (header.version != '1' && header.version != '2'))
        RETURN_ERROR_AS_TRUE();

    if (header.version == '2'
        && readAt(WOZ2_BIT_TIMING_OFFSET, &_bitTiming, sizeof(_bitTiming)).is_error())
        RETURN_ERROR_AS_TRUE();

    // A 5.25" WOZ has one side
    std::array<uint8_t, FLUX_MAX_TRACKS> &trackMap = _trackMap[0];
    if (readAt(WOZ_TMAP_OFFSET, trackMap.data(), trackMap.size()).is_error())
        RETURN_ERROR_AS_TRUE();

    // Only tracks the map names can ever be under the head.
    for (uint8_t index : trackMap)
    {
        if (index == NO_TRACK)
            continue;
        if (index >= FLUX_MAX_TRACKS)
            RETURN_ERROR_AS_TRUE();
        if (_tracks[index].bits != nullptr)
            continue;
        if ((header.version == '1' ? loadWOZ1Track(index) : loadWOZ2Track(index)).is_error())
            RETURN_ERROR_AS_TRUE();
    }

    // A 5.25" WOZ numbers four tracks to each cylinder.
    for (uint8_t number = FLUX_MAX_TRACKS; number > 0 && _cylinders == 0; number--)
        if (trackMap[number - 1] != NO_TRACK)
            _cylinders = (number - 1) / 4 + 1;
    RETURN_SUCCESS_AS_FALSE();
}
