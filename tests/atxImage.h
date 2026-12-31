#ifndef ATX_IMAGE_H
#define ATX_IMAGE_H

// Builds ATX images byte by byte for the tests, as
// http://a8preservation.com/#/guides/atx lays them out.

#include <cstdint>
#include <cstring>
#include <vector>

#include "global_types.h"

namespace atxImage
{

constexpr uint16_t NO_WEAK_DATA = 0xFFFF;

constexpr uint8_t STATUS_LOST_DATA = 0x04;
constexpr uint8_t STATUS_CRC_ERROR = 0x08;
constexpr uint8_t STATUS_MISSING_DATA = 0x10;
constexpr uint8_t STATUS_DELETED = 0x20;

constexpr uint8_t DENSITY_SINGLE = 0;
constexpr uint8_t DENSITY_MEDIUM = 1;
constexpr uint8_t DENSITY_DOUBLE = 2;

constexpr size_t HEADER_SIZE = 48;
constexpr size_t RECORD_HEADER_SIZE = 8;
constexpr size_t TRACK_HEADER_SIZE = 24;
constexpr size_t CHUNK_HEADER_SIZE = 8;
constexpr size_t SECTOR_HEADER_SIZE = 8;

struct Sector
{
    uint8_t number;
    uint8_t status = 0;
    uint16_t position = 0;
    std::vector<uint8_t> data;
    uint16_t weakOffset = NO_WEAK_DATA;
    int extendedCode = -1; // 0 to 3 for 128 to 1024 bytes
};

inline void put16(std::vector<uint8_t> &out, uint16_t value)
{
    u16le_t field;
    field = value;
    out.insert(out.end(), field.bytes, field.bytes + sizeof(field.bytes));
}

inline void put32(std::vector<uint8_t> &out, uint32_t value)
{
    u32le_t field;
    field = value;
    out.insert(out.end(), field.bytes, field.bytes + sizeof(field.bytes));
}

inline void putChunk(std::vector<uint8_t> &out, uint32_t length, uint8_t type,
                     uint8_t index = 0, uint16_t headerData = 0)
{
    put32(out, length);
    out.push_back(type);
    out.push_back(index);
    put16(out, headerData);
}

inline std::vector<uint8_t> sectorBytes(uint8_t seed, size_t size)
{
    std::vector<uint8_t> bytes(size);
    for (size_t idx = 0; idx < size; idx++)
        bytes[idx] = static_cast<uint8_t>(seed * 7 + idx);
    return bytes;
}

// One track record: its header, the sector list, the data, then any weak and
// extended chunks. dataFirst puts the data chunk before the list. headerPadding makes the
// track header that many bytes longer.
inline std::vector<uint8_t> track(uint8_t trackNumber, const std::vector<Sector> &sectors,
                                  bool dataFirst = false, size_t headerPadding = 0)
{
    std::vector<uint8_t> data;
    for (const Sector &sector : sectors)
        data.insert(data.end(), sector.data.begin(), sector.data.end());

    size_t listLength = CHUNK_HEADER_SIZE + SECTOR_HEADER_SIZE * sectors.size();
    size_t dataLength = CHUNK_HEADER_SIZE + data.size();
    size_t headerSize = RECORD_HEADER_SIZE + TRACK_HEADER_SIZE + headerPadding;
    size_t dataStart = headerSize + CHUNK_HEADER_SIZE + (dataFirst ? 0 : listLength);

    std::vector<uint8_t> list;
    putChunk(list, listLength, 0x01);
    size_t offset = dataStart;
    for (const Sector &sector : sectors)
    {
        list.push_back(sector.number);
        list.push_back(sector.status);
        put16(list, sector.position);
        put32(list, sector.data.empty() ? 0 : offset);
        offset += sector.data.size();
    }

    std::vector<uint8_t> dataChunk;
    putChunk(dataChunk, dataLength, 0x00);
    dataChunk.insert(dataChunk.end(), data.begin(), data.end());

    std::vector<uint8_t> body;
    body.push_back(trackNumber);
    body.push_back(0);
    put16(body, sectors.size());
    put16(body, 0);
    put16(body, 0);
    put32(body, 0);
    put32(body, headerSize);
    body.resize(TRACK_HEADER_SIZE + headerPadding, 0);
    const std::vector<uint8_t> &first = dataFirst ? dataChunk : list;
    const std::vector<uint8_t> &second = dataFirst ? list : dataChunk;
    body.insert(body.end(), first.begin(), first.end());
    body.insert(body.end(), second.begin(), second.end());
    for (size_t idx = 0; idx < sectors.size(); idx++)
    {
        if (sectors[idx].weakOffset != NO_WEAK_DATA)
            putChunk(body, CHUNK_HEADER_SIZE, 0x10, idx, sectors[idx].weakOffset);
        if (sectors[idx].extendedCode >= 0)
            putChunk(body, CHUNK_HEADER_SIZE, 0x11, idx, sectors[idx].extendedCode);
    }
    putChunk(body, 0, 0);

    std::vector<uint8_t> record;
    put32(record, RECORD_HEADER_SIZE + body.size());
    put16(record, 0x0000);
    put16(record, 0);
    record.insert(record.end(), body.begin(), body.end());
    return record;
}

inline std::vector<uint8_t> image(uint8_t density,
                                  const std::vector<std::vector<uint8_t>> &tracks)
{
    std::vector<uint8_t> bytes = {'A', 'T', '8', 'X'};
    bytes.resize(18, 0);
    bytes.push_back(density);
    bytes.push_back(0);
    bytes.resize(28, 0);
    put32(bytes, HEADER_SIZE);
    put32(bytes, 0); // end, filled in below
    bytes.resize(HEADER_SIZE, 0);
    for (const std::vector<uint8_t> &record : tracks)
        bytes.insert(bytes.end(), record.begin(), record.end());
    std::vector<uint8_t> end;
    put32(end, bytes.size());
    memcpy(&bytes[32], end.data(), end.size());
    return bytes;
}

// Sectors 1 to count in order, each full of its own bytes and spread around the track.
inline std::vector<Sector> plainSectors(uint8_t count, uint16_t size)
{
    std::vector<Sector> sectors;
    for (uint8_t number = 1; number <= count; number++)
        sectors.push_back({number, 0, static_cast<uint16_t>(number * 1000),
                           sectorBytes(number, size)});
    return sectors;
}

} // namespace atxImage

#endif // ATX_IMAGE_H
