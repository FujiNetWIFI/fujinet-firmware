#ifndef TRACK_GEOMETRY_H
#define TRACK_GEOMETRY_H

#include <cstdint>
#include <optional>

constexpr uint32_t TRACK_POSITIONS_PER_TURN = 65536;

// How a track was recorded: FM is single density and MFM is double density. UNKNOWN means
// the image doesn't say.
enum class TrackEncoding : uint8_t
{
    UNKNOWN,
    FM,
    MFM,
};

struct TrackGeometry
{
    uint8_t sectorCount;
    uint16_t sectorSize; // some sectors may be a different size
    TrackEncoding encoding = TrackEncoding::UNKNOWN;
};

// All three count from zero.
struct CHS
{
    uint16_t cylinder;
    uint8_t side;
    uint8_t sector;
};

// What the controller reads from a sector's address mark.
struct SectorAddress
{
    uint16_t cylinder;
    uint8_t side;
    uint8_t sector;

    // 0 = 128 bytes, 1 = 256, 2 = 512, 3 = 1024
    uint8_t sizeCode;
};

// What the disk controller reported when it read the sector on the original disk.
struct SectorStatus
{
    bool addressCRCError = false;
    bool dataCRCError = false;
    bool deleted = false;
    bool noData = false;
    bool lostData = false;
};

// One sector on a track. Several sectors on the same track can have the same address.
struct RecordedSector
{
    SectorAddress address;
    SectorStatus status;
    TrackEncoding encoding;

    // How far around the track the sector starts, counted from the index hole. A full
    // turn is TRACK_POSITIONS_PER_TURN.
    uint16_t position;

    // Bytes of data the sector has, which can differ from the size in its address mark.
    uint16_t size;

    // Bytes from here to the end read back differently every time.
    std::optional<uint16_t> weakOffset;
};

// The kind of data mark a write puts before the sector's data.
enum class DataMark : uint8_t
{
    NORMAL,
    DELETED,
};

#endif // TRACK_GEOMETRY_H
