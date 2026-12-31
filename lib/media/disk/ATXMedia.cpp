#include "ATXMedia.h"
#include "debug.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <new>

constexpr uint32_t ATX_MAGIC = 0x41543858; // "AT8X"
constexpr uint16_t ATX_RECORD_TRACK = 0x0000;
// One turn, in the 8 microsecond units of a sector's position.
constexpr uint32_t ATX_POSITIONS_PER_TURN = 26042;

// Sector status bits, as the image records them.
constexpr uint8_t ATX_SECTOR_LOST_DATA = 0x04;
constexpr uint8_t ATX_SECTOR_CRC_ERROR = 0x08;
constexpr uint8_t ATX_SECTOR_MISSING_DATA = 0x10;
constexpr uint8_t ATX_SECTOR_DELETED = 0x20;

enum class ATXChunk : uint8_t
{
    SECTOR_DATA = 0x00,
    SECTOR_LIST = 0x01,
    WEAK_SECTOR = 0x10,
    EXTENDED_HEADER = 0x11,
};

struct ATXHeader
{
    u32be_t magic;
    u16le_t version;
    u16le_t minVersion;
    u16le_t creator;
    u16le_t creatorVersion;
    u32le_t flags;
    u16le_t imageType;
    uint8_t density;
    uint8_t reserved1;
    u32le_t imageId;
    u16le_t imageVersion;
    u16le_t reserved2;
    u32le_t start;
    u32le_t end;
} __attribute__((packed));

struct ATXRecordHeader
{
    u32le_t length;
    u16le_t type;
    u16le_t reserved;
} __attribute__((packed));

struct ATXTrackHeader
{
    uint8_t trackNumber;
    uint8_t reserved1;
    u16le_t sectorCount;
    u16le_t rate;
    u16le_t reserved2;
    u32le_t flags;
    u32le_t headerSize; // the record header and this one, plus any padding
    uint8_t reserved3[8];
} __attribute__((packed));

struct ATXChunkHeader
{
    u32le_t length;
    uint8_t type;
    uint8_t sectorIndex;
    u16le_t headerData;
} __attribute__((packed));

struct ATXSectorHeader
{
    uint8_t number;
    uint8_t status;
    u16le_t position;
    u32le_t startData; // from the start of the track record
} __attribute__((packed));

// If the CRC and missing-data bits are both set, the CRC error is in the sector's address
// mark, not its data.
static SectorStatus sectorStatus(uint8_t status)
{
    SectorStatus result;
    bool crcError = (status & ATX_SECTOR_CRC_ERROR) != 0;
    result.noData = (status & ATX_SECTOR_MISSING_DATA) != 0;
    result.addressCRCError = crcError && result.noData;
    result.dataCRCError = crcError && !result.noData;
    result.deleted = (status & ATX_SECTOR_DELETED) != 0;
    result.lostData = (status & ATX_SECTOR_LOST_DATA) != 0;
    return result;
}

// Rounds to the nearest unit, so converting back gives the exact position in the image.
static uint16_t turnPosition(uint16_t atxPosition)
{
    if (atxPosition >= ATX_POSITIONS_PER_TURN)
        return 0;
    return (atxPosition * TRACK_POSITIONS_PER_TURN + ATX_POSITIONS_PER_TURN / 2)
        / ATX_POSITIONS_PER_TURN;
}

ATXMedia::~ATXMedia()
{
    for (Track &track : _tracks)
    {
        freeSectors(track);
        if (track.data != nullptr)
            _psram.deallocate(track.data, track.dataSize);
    }
}

void ATXMedia::freeSectors(Track &track)
{
    if (track.sectors != nullptr)
        _psram.deallocate(track.sectors, track.sectorCount * sizeof(RecordedSector));
    if (track.sectorStarts != nullptr)
        _psram.deallocate(track.sectorStarts, track.sectorCount * sizeof(uint32_t));
    track.sectors = nullptr;
    track.sectorStarts = nullptr;
    track.sectorCount = 0;
    track.listed = false;
}

TrackGeometry ATXMedia::trackGeometry(uint16_t cylinder, uint8_t side) const
{
    if (cylinder >= ATX_TRACKS || side != 0)
        return {0, 0};
    uint8_t sectorCount = _density == Density::MEDIUM ? 26 : 18;
    uint16_t sectorSize = _density == Density::DOUBLE ? 256 : 128;
    TrackEncoding encoding = TrackEncoding::UNKNOWN;
    if (_density == Density::SINGLE)
        encoding = TrackEncoding::FM;
    else if (_density == Density::MEDIUM || _density == Density::DOUBLE)
        encoding = TrackEncoding::MFM;
    return {sectorCount, sectorSize, encoding};
}

uint32_t ATXMedia::sectorCount() const
{
    return cylinderCount() * trackGeometry(0, 0).sectorCount;
}

std::span<const RecordedSector> ATXMedia::trackSectors(uint16_t cylinder, uint8_t side) const
{
    if (cylinder >= ATX_TRACKS || side != 0 || !_tracks[cylinder].listed)
        return {};
    return {_tracks[cylinder].sectors, _tracks[cylinder].sectorCount};
}

error_is_true ATXMedia::readRecorded(uint16_t cylinder, uint8_t side, size_t index,
                                     ByteBuffer &buffer)
{
    std::span<const RecordedSector> sectors = trackSectors(cylinder, side);
    if (index >= sectors.size() || sectors[index].status.noData)
        RETURN_ERROR_AS_TRUE();

    const Track &track = _tracks[cylinder];
    uint32_t start = track.sectorStarts[index];
    if (track.data == nullptr || start < track.dataStart
        || start - track.dataStart >= track.dataSize)
        RETURN_ERROR_AS_TRUE();

    uint32_t offset = start - track.dataStart;
    uint32_t size = std::min<uint32_t>(sectors[index].size, track.dataSize - offset);
    buffer.assign(track.data + offset, track.data + offset + size);
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true ATXMedia::writeRecorded(uint16_t /*cylinder*/, uint8_t /*side*/,
                                      size_t /*index*/, const ByteBuffer & /*buffer*/,
                                      DataMark /*mark*/)
{
    RETURN_ERROR_AS_TRUE();
}

error_is_true ATXMedia::attach()
{
    ATXHeader header;
    if (fnio::fseek(_fileh, 0, SEEK_SET) != 0
        || fnio::fread(&header, 1, sizeof(header), _fileh) != sizeof(header)
        || header.magic != ATX_MAGIC)
        RETURN_ERROR_AS_TRUE();
    _density = static_cast<Density>(header.density);

    if (fnio::fseek(_fileh, header.start, SEEK_SET) != 0)
        RETURN_ERROR_AS_TRUE();
    // Stop at the first bad record, but keep the tracks already loaded.
    while (loadRecord().is_success())
        ;
    RETURN_SUCCESS_AS_FALSE();
}

// Callers subtract a header's size from a length in the image. If the length is too
// short, count wraps around to a huge number. Seeking by that would go backwards, and
// could read the same bytes forever.
error_is_true ATXMedia::skipBytes(uint32_t count)
{
    if (count > INT32_MAX)
    {
        Debug_printf("bad length in ATX, can't skip %lu bytes\r\n",
                     static_cast<unsigned long>(count));
        RETURN_ERROR_AS_TRUE();
    }
    RETURN_ERROR_IF(fnio::fseek(_fileh, count, SEEK_CUR) != 0);
}

error_is_true ATXMedia::loadRecord()
{
    long recordStart = fnio::ftell(_fileh);
    ATXRecordHeader record;
    if (recordStart < 0 || fnio::fread(&record, 1, sizeof(record), _fileh) != sizeof(record))
        RETURN_ERROR_AS_TRUE();
    if (record.type != ATX_RECORD_TRACK)
        return skipBytes(record.length - sizeof(record));
    return loadTrack(recordStart);
}

error_is_true ATXMedia::loadTrack(uint32_t recordStart)
{
    ATXTrackHeader header;
    if (fnio::fread(&header, 1, sizeof(header), _fileh) != sizeof(header)
        || header.trackNumber >= ATX_TRACKS || _tracks[header.trackNumber].loaded)
        RETURN_ERROR_AS_TRUE();

    Track &track = _tracks[header.trackNumber];
    track.loaded = true;
    uint32_t padding = header.headerSize - sizeof(header) - sizeof(ATXRecordHeader);
    if (padding > 0 && skipBytes(padding).is_error())
        RETURN_ERROR_AS_TRUE();

    // Weak and extended chunks change a sector, and they can come before the sector list.
    if (allocateSectors(track, header.trackNumber, header.sectorCount).is_error())
        RETURN_ERROR_AS_TRUE();

    // Whatever loaded before an error is kept.
    return loadChunks(track, recordStart);
}

error_is_true ATXMedia::allocateSectors(Track &track, uint8_t trackNum, uint16_t count)
{
    if (count == 0)
        RETURN_SUCCESS_AS_FALSE();

    track.sectorCount = count;
    track.sectors = static_cast<RecordedSector *>(
        _psram.allocate(count * sizeof(RecordedSector)));
    track.sectorStarts = static_cast<uint32_t *>(_psram.allocate(count * sizeof(uint32_t)));
    if (track.sectors == nullptr || track.sectorStarts == nullptr)
    {
        freeSectors(track);
        RETURN_ERROR_AS_TRUE();
    }

    TrackGeometry geometry = trackGeometry(trackNum, 0);
    uint8_t sizeCode = geometry.sectorSize == 256 ? 1 : 0;
    for (uint16_t idx = 0; idx < count; idx++)
    {
        RecordedSector *sector = new (&track.sectors[idx]) RecordedSector;
        sector->address = {trackNum, 0, 0, sizeCode};
        sector->encoding = geometry.encoding;
        sector->position = 0;
        sector->size = geometry.sectorSize;
        track.sectorStarts[idx] = 0;
    }
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true ATXMedia::loadChunks(Track &track, uint32_t recordStart)
{
    while (true)
    {
        ATXChunkHeader chunk;
        if (fnio::fread(&chunk, 1, sizeof(chunk), _fileh) != sizeof(chunk))
            RETURN_ERROR_AS_TRUE();
        if (chunk.length == 0)
            RETURN_SUCCESS_AS_FALSE();
        if (loadChunk(track, chunk, recordStart).is_error())
            RETURN_ERROR_AS_TRUE();
    }
}

error_is_true ATXMedia::loadChunk(Track &track, const ATXChunkHeader &chunk,
                                  uint32_t recordStart)
{
    uint32_t bodyLength = chunk.length - sizeof(chunk);
    switch (static_cast<ATXChunk>(chunk.type))
    {
    case ATXChunk::SECTOR_LIST:
        return loadSectorList(track);
    case ATXChunk::SECTOR_DATA:
        return loadSectorData(track, bodyLength, recordStart);
    case ATXChunk::WEAK_SECTOR:
        if (chunk.sectorIndex >= track.sectorCount)
            RETURN_ERROR_AS_TRUE();
        track.sectors[chunk.sectorIndex].weakOffset = chunk.headerData;
        RETURN_SUCCESS_AS_FALSE();
    case ATXChunk::EXTENDED_HEADER:
        if (chunk.sectorIndex >= track.sectorCount || chunk.headerData > 3)
            RETURN_ERROR_AS_TRUE();
        track.sectors[chunk.sectorIndex].address.sizeCode = chunk.headerData;
        RETURN_SUCCESS_AS_FALSE();
    default:
        return skipBytes(bodyLength);
    }
}

error_is_true ATXMedia::loadSectorList(Track &track)
{
    if (track.sectorCount == 0)
        RETURN_SUCCESS_AS_FALSE();

    std::unique_ptr<ATXSectorHeader[]> headers(
        new (std::nothrow) ATXSectorHeader[track.sectorCount]);
    size_t listSize = track.sectorCount * sizeof(ATXSectorHeader);
    if (headers == nullptr || fnio::fread(headers.get(), 1, listSize, _fileh) != listSize)
        RETURN_ERROR_AS_TRUE();

    for (uint16_t idx = 0; idx < track.sectorCount; idx++)
    {
        track.sectors[idx].address.sector = headers[idx].number;
        track.sectors[idx].status = sectorStatus(headers[idx].status);
        track.sectors[idx].position = turnPosition(headers[idx].position);
        track.sectorStarts[idx] = headers[idx].startData;
    }
    track.listed = true;
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true ATXMedia::loadSectorData(Track &track, uint32_t length, uint32_t recordStart)
{
    if (track.data != nullptr)
        _psram.deallocate(track.data, track.dataSize);
    track.data = nullptr;
    track.dataSize = 0;
    if (length == 0)
        RETURN_SUCCESS_AS_FALSE();
    // Too large means the chunk's length was shorter than its header, so the subtraction
    // wrapped around.
    if (length > INT32_MAX)
        RETURN_ERROR_AS_TRUE();

    long dataOffset = fnio::ftell(_fileh);
    void *memory = _psram.allocate(length);
    if (dataOffset < 0 || memory == nullptr)
    {
        if (memory != nullptr)
            _psram.deallocate(memory, length);
        RETURN_ERROR_AS_TRUE();
    }
    if (fnio::fread(memory, 1, length, _fileh) != length)
    {
        _psram.deallocate(memory, length);
        RETURN_ERROR_AS_TRUE();
    }
    track.data = static_cast<uint8_t *>(memory);
    track.dataSize = length;
    track.dataStart = dataOffset - recordStart;
    RETURN_SUCCESS_AS_FALSE();
}
