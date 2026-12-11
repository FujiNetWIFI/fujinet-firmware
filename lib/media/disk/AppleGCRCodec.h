#ifndef APPLEGCRCODEC_H
#define APPLEGCRCODEC_H

#include "global_types.h"

#include <cstddef>
#include <cstdint>

// Apple's GCR disk formats: the 6-and-2 code, and the track layouts of the
// 5.25" Disk II and the 3.5" 400K/800K drive. Tracks are bitstreams, most
// significant bit first.
class AppleGCRCodec
{
public:
    static uint8_t encode6and2(uint8_t value);
    // -1 if diskByte isn't a 6-and-2 code
    static int decode6and2(uint8_t diskByte);

    // A Disk II track holds 16 sectors of 256 bytes.
    static constexpr int DISK2_SECTORS = 16;
    static constexpr size_t DISK2_TRACK_BYTES = 6646;
    static constexpr size_t DISK2_SECTOR_SIZE = 256;
    static constexpr size_t DISK2_ENCODED_SECTOR = 343;

    // Encodes a track's 16 sectors, in the order they pass the head, into
    // dest, which must hold DISK2_TRACK_BYTES zeroed bytes. Returns the
    // track's length in bits.
    static uint32_t encodeDisk2Track(uint8_t *dest, const uint8_t *sectors, uint8_t track);

    // Decodes the DISK2_ENCODED_SECTOR nibbles of a data field into
    // DISK2_SECTOR_SIZE bytes of dest, which must hold DISK2_ENCODED_SECTOR.
    // An error if the checksum doesn't match, though dest is filled either way.
    static success_is_true decodeDisk2Sector(uint8_t *dest, const uint8_t *nibbles);

    struct Disk2WrittenSector
    {
        int sector;
        success_is_true checksum{false};
        uint8_t data[DISK2_SECTOR_SIZE];
    };

    // The disk bytes a drive's read latch takes from bitCount bits: bits shift in
    // until the top one is set. Returns how many it put in dest, at most maxCount.
    static size_t latchBytes(const uint8_t *bits, uint32_t bitCount, uint8_t *dest,
                             size_t maxCount);

    // Finds the data field in count disk bytes the computer wrote, starting
    // trackBegin bits into a track encodeDisk2Track() laid out. The sector is
    // the one whose place on the track the write started in.
    static success_is_true decodeDisk2Write(const uint8_t *nibbles, size_t count,
                                            size_t trackBegin, Disk2WrittenSector &found);

    // A 3.5" disk has 80 cylinders in five speed zones of 12 down to 8
    // sectors, each 512 bytes of data and 12 of tags.
    static constexpr int DISK35_CYLINDERS = 80;
    static constexpr int DISK35_ZONES = 5;
    static constexpr int DISK35_MAX_SECTORS = 12;
    static constexpr size_t DISK35_SECTOR_SIZE = 512;
    static constexpr size_t DISK35_TAG_SIZE = 12;
    static constexpr size_t DISK35_SECTOR_TOTAL = DISK35_TAG_SIZE + DISK35_SECTOR_SIZE;
    static constexpr size_t DISK35_ENCODED_SECTOR = 703;
    static constexpr uint8_t DISK35_BIT_TIMING = 16; // in 125 ns units
    // The format byte: sides and a 2:1 interleave
    static constexpr uint8_t DISK35_FORMAT_SINGLE_SIDED = 0x02;
    static constexpr uint8_t DISK35_FORMAT_DOUBLE_SIDED = 0x22;
    static constexpr uint32_t DISK35_400K_BYTES = 409600;
    static constexpr uint32_t DISK35_800K_BYTES = 819200;

    // A data field found in what the computer wrote. cylinder, side, and
    // format come from an address field just before it, or are -1, -1, and 0.
    struct Disk35WrittenSector
    {
        int sector;
        int cylinder;
        int side;
        uint8_t format;
        success_is_true checksum{false};
        uint8_t data[DISK35_SECTOR_TOTAL]; // tags, then data
    };

    static int disk35SectorsPerTrack(int cylinder);
    // The sectors on one side of every cylinder before this one
    static int disk35SectorsBefore(int cylinder);
    // A whole number of bytes, as long as a real disk's track in that zone
    static uint32_t disk35TrackBits(int cylinder);
    static size_t disk35TrackBytes(int cylinder);

    // Encodes the DISK35_SECTOR_TOTAL bytes of a sector into
    // DISK35_ENCODED_SECTOR 6-bit values, not yet through encode6and2().
    static void encodeDisk35Sector(const uint8_t *sector, uint8_t *encoded);
    // The reverse of encodeDisk35Sector(); an error if the checksum doesn't match,
    // though sector is filled either way.
    static success_is_true decodeDisk35Sector(const uint8_t *encoded, uint8_t *sector);

    // Encodes the sectors of one track, in logical order, into dest, which
    // must hold disk35TrackBytes(cylinder). tags is nullptr for zeroed tags.
    // Returns the track's length in bits, or 0 if it doesn't fit.
    static uint32_t encodeDisk35Track(const uint8_t *sectors, const uint8_t *tags,
                                      int cylinder, int side, uint8_t format, uint8_t *dest,
                                      size_t destSize);

    // Rewrites one sector's data field in a track encodeDisk35Track() built.
    static success_is_true patchDisk35Sector(uint8_t *track, size_t trackSize, int cylinder,
                                             uint8_t format, int sector,
                                             const uint8_t *sectorData);

    // Finds the data fields in bitCount bits the computer wrote, at any bit
    // alignment. Returns how many it put in found.
    static int decodeDisk35Write(const uint8_t *bits, uint32_t bitCount,
                                 Disk35WrittenSector *found, int maxFound);
};

#endif /* APPLEGCRCODEC_H */
