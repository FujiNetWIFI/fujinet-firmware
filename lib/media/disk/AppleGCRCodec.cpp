#include "AppleGCRCodec.h"

#include <array>
#include <cstring>

// The 3.5" track layout follows
// https://github.com/lampmerchant/tashnotes/tree/main/macintosh/floppy, and
// its sector encoding is the one in the Macintosh ROM, MAME, and FluxEngine.
//
// The Disk II encoding comes from dsk2woz (https://github.com/TomHarte/dsk2woz):
/* MIT License

Copyright (c) 2018 Thomas Harte

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
 */

namespace
{

constexpr uint8_t GCR_6AND2[64] = {
    0x96, 0x97, 0x9a, 0x9b, 0x9d, 0x9e, 0x9f, 0xa6,
    0xa7, 0xab, 0xac, 0xad, 0xae, 0xaf, 0xb2, 0xb3,
    0xb4, 0xb5, 0xb6, 0xb7, 0xb9, 0xba, 0xbb, 0xbc,
    0xbd, 0xbe, 0xbf, 0xcb, 0xcd, 0xce, 0xcf, 0xd3,
    0xd6, 0xd7, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde,
    0xdf, 0xe5, 0xe6, 0xe7, 0xe9, 0xea, 0xeb, 0xec,
    0xed, 0xee, 0xef, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6,
    0xf7, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff,
};

constexpr std::array<int8_t, 256> decodeTable()
{
    std::array<int8_t, 256> table = {};
    for (int8_t &entry : table)
        entry = -1;
    for (int value = 0; value < 64; value++)
        table[GCR_6AND2[value]] = static_cast<int8_t>(value);
    return table;
}

constexpr std::array<int8_t, 256> GCR_6AND2_DECODE = decodeTable();

constexpr uint8_t ADDRESS_MARK[3] = {0xd5, 0xaa, 0x96};
constexpr uint8_t DATA_MARK[3] = {0xd5, 0xaa, 0xad};

// Writes whole bytes at any bit position into a zeroed buffer. A byte past
// the end is counted but not stored, so a caller can tell a track didn't fit.
class BitWriter
{
public:
    BitWriter(uint8_t *buffer, size_t capacity) : _buffer(buffer), _capacity(capacity) {}

    void writeByte(uint8_t value)
    {
        size_t index = _position / 8;
        unsigned shift = _position % 8;
        if (index < _capacity)
            _buffer[index] |= value >> shift;
        if (shift != 0 && index + 1 < _capacity)
            _buffer[index + 1] |= static_cast<uint8_t>(value << (8 - shift));
        _position += 8;
    }

    void writeBytes(const uint8_t *values, size_t count)
    {
        while (count-- > 0)
            writeByte(*values++);
    }

    // Zero bits, since the buffer starts zeroed
    void skipBits(unsigned count) { _position += count; }

    uint32_t position() const { return _position; }

private:
    uint8_t *_buffer;
    size_t _capacity;
    uint32_t _position = 0;
};

// ---- Disk II ----

constexpr uint8_t DISK2_VOLUME = 254;
constexpr uint8_t DISK2_EPILOGUE[3] = {0xde, 0xaa, 0xeb};

// A sync byte is eight ones and two zeros, so the drive finds byte edges.
void writeDisk2Sync(BitWriter &writer, int count)
{
    while (count-- > 0)
    {
        writer.writeByte(0xff);
        writer.skipBits(2);
    }
}

void write4and4(BitWriter &writer, uint8_t value)
{
    writer.writeByte((value >> 1) | 0xaa);
    writer.writeByte(value | 0xaa);
}

// The 256 bytes of a sector as 343 disk bytes: 86 of the low two bits of
// every byte, 256 of the high six, and a checksum, each the exclusive or
// of itself and the one before.
void encodeDisk2Sector(uint8_t *dest, const uint8_t *sector)
{
    constexpr uint8_t BIT_REVERSE[4] = {0, 2, 1, 3};
    for (size_t idx = 0; idx < 84; idx++)
        dest[idx] = BIT_REVERSE[sector[idx] & 3] | (BIT_REVERSE[sector[idx + 86] & 3] << 2)
                    | (BIT_REVERSE[sector[idx + 172] & 3] << 4);
    dest[84] = BIT_REVERSE[sector[84] & 3] | (BIT_REVERSE[sector[170] & 3] << 2);
    dest[85] = BIT_REVERSE[sector[85] & 3] | (BIT_REVERSE[sector[171] & 3] << 2);

    for (size_t idx = 0; idx < 256; idx++)
        dest[86 + idx] = sector[idx] >> 2;

    dest[342] = dest[341];
    for (size_t idx = 341; idx > 0; idx--)
        dest[idx] ^= dest[idx - 1];

    for (size_t idx = 0; idx < AppleGCRCodec::DISK2_ENCODED_SECTOR; idx++)
        dest[idx] = GCR_6AND2[dest[idx]];
}

// ---- 3.5" ----

// Five sync bytes of ten bits packed into six whole bytes
constexpr uint8_t DISK35_SYNC[6] = {0xff, 0x3f, 0xcf, 0xf3, 0xfc, 0xff};
constexpr uint8_t DISK35_ADDRESS_EPILOGUE[4] = {0xde, 0xaa, 0xff, 0xff};
constexpr uint8_t DISK35_DATA_EPILOGUE[3] = {0xde, 0xaa, 0xff};

// A real drive writes about 40 bytes of sync between sectors.
constexpr int SYNC_BEFORE_ADDRESS = 5;
constexpr int SYNC_BEFORE_DATA = 1;

constexpr int ZONE_SECTORS[AppleGCRCodec::DISK35_ZONES] = {12, 11, 10, 9, 8};

// The drive turns at 394, 429, 472, 525, and 590 rpm in the five zones.
// These come from an Applesauce capture of a real 400K disk, rounded down
// to a whole byte, so a track is as long as a real one.
constexpr uint32_t ZONE_BITS[AppleGCRCodec::DISK35_ZONES] = {74432, 68272, 61880, 55688,
                                                             49312};

// Where each part of a sector's slot on a track starts, as encodeDisk35Track() lays it out
constexpr size_t SLOT_ADDRESS_BYTES = SYNC_BEFORE_ADDRESS * sizeof(DISK35_SYNC)
                                      + sizeof(ADDRESS_MARK) + 5
                                      + sizeof(DISK35_ADDRESS_EPILOGUE);
constexpr size_t SLOT_DATA_HEAD = SYNC_BEFORE_DATA * sizeof(DISK35_SYNC) + sizeof(DATA_MARK)
                                  + 1;
constexpr size_t SLOT_BYTES = SLOT_ADDRESS_BYTES + SLOT_DATA_HEAD
                              + AppleGCRCodec::DISK35_ENCODED_SECTOR
                              + sizeof(DISK35_DATA_EPILOGUE);

int zoneOf(int cylinder)
{
    if (cylinder < 0)
        cylinder = 0;
    if (cylinder >= AppleGCRCodec::DISK35_CYLINDERS)
        cylinder = AppleGCRCodec::DISK35_CYLINDERS - 1;
    return cylinder / 16;
}

void writeDisk35Sync(BitWriter &writer, int groups)
{
    while (groups-- > 0)
        writer.writeBytes(DISK35_SYNC, sizeof(DISK35_SYNC));
}

int interleaveOf(uint8_t format)
{
    int interleave = format & 0x1f;
    return interleave < 1 ? 1 : interleave;
}

// The logical sector in each physical slot of a track
void sectorOrder(int sectorCount, int interleave, int *order)
{
    for (int slot = 0; slot < sectorCount; slot++)
        order[slot] = -1;
    for (int sector = 0, slot = 0; sector < sectorCount; sector++)
    {
        while (order[slot] != -1)
            slot = (slot + 1) % sectorCount;
        order[slot] = sector;
        slot = (slot + interleave) % sectorCount;
    }
}

// Where a sector's encoded data starts on a track; 0 if it isn't on the track
size_t sectorDataOffset(int cylinder, uint8_t format, int sector)
{
    const int sectorCount = AppleGCRCodec::disk35SectorsPerTrack(cylinder);
    if (sector < 0 || sector >= sectorCount)
        return 0;

    int order[AppleGCRCodec::DISK35_MAX_SECTORS];
    sectorOrder(sectorCount, interleaveOf(format), order);
    for (int slot = 0; slot < sectorCount; slot++)
        if (order[slot] == sector)
            return slot * SLOT_BYTES + SLOT_ADDRESS_BYTES + SLOT_DATA_HEAD;
    return 0;
}

// Reads count bytes starting at bit position; bits past the end read as zero.
void readBytesAt(const uint8_t *bits, uint32_t bitCount, uint32_t position, uint8_t *out,
                 int count)
{
    for (int idx = 0; idx < count; idx++)
    {
        uint8_t value = 0;
        for (int bit = 0; bit < 8; bit++)
        {
            uint32_t at = position + static_cast<uint32_t>(idx) * 8 + bit;
            int set = at < bitCount ? (bits[at / 8] >> (7 - at % 8)) & 1 : 0;
            value = static_cast<uint8_t>((value << 1) | set);
        }
        out[idx] = value;
    }
}

} // namespace

uint8_t AppleGCRCodec::encode6and2(uint8_t value)
{
    return GCR_6AND2[value & 0x3f];
}

int AppleGCRCodec::decode6and2(uint8_t diskByte)
{
    return GCR_6AND2_DECODE[diskByte];
}

uint32_t AppleGCRCodec::encodeDisk2Track(uint8_t *dest, const uint8_t *sectors, uint8_t track,
                                         bool prodosOrder)
{
    BitWriter writer(dest, DISK2_TRACK_BYTES);
    writeDisk2Sync(writer, 16);

    for (uint8_t sector = 0; sector < 16; sector++)
    {
        writer.writeBytes(ADDRESS_MARK, sizeof(ADDRESS_MARK));
        write4and4(writer, DISK2_VOLUME);
        write4and4(writer, track);
        write4and4(writer, sector);
        write4and4(writer, DISK2_VOLUME ^ track ^ sector);
        writer.writeBytes(DISK2_EPILOGUE, sizeof(DISK2_EPILOGUE));
        writeDisk2Sync(writer, 7);

        writer.writeBytes(DATA_MARK, sizeof(DATA_MARK));
        // Where the file keeps the sector this slot holds
        int stored = sector == 15 ? 15 : sector * (prodosOrder ? 8 : 7) % 15;
        uint8_t encoded[DISK2_ENCODED_SECTOR];
        encodeDisk2Sector(encoded, &sectors[stored * DISK2_SECTOR_SIZE]);
        writer.writeBytes(encoded, sizeof(encoded));
        writer.writeBytes(DISK2_EPILOGUE, sizeof(DISK2_EPILOGUE));
        writeDisk2Sync(writer, 16);
    }
    return writer.position();
}

uint16_t AppleGCRCodec::decodeDisk2Sector(uint8_t *dest, const uint8_t *nibbles)
{
    constexpr uint8_t BIT_REVERSE[4] = {0, 2, 1, 3};

    for (size_t idx = 0; idx < DISK2_ENCODED_SECTOR; idx++)
    {
        int value = decode6and2(nibbles[idx]);
        dest[idx] = value < 0 ? 0 : value;
    }
    for (size_t idx = 0; idx < DISK2_ENCODED_SECTOR - 2; idx++)
        dest[idx + 1] ^= dest[idx];

    uint16_t checksum = (dest[341] << 8) | dest[342];

    for (int idx = 85; idx >= 0; idx--)
    {
        uint8_t lowBits = dest[idx];
        for (int part = 0; part < 3; part++)
            dest[idx + part * 86] = (dest[idx + (part + 1) * 86] << 2)
                                    | BIT_REVERSE[(lowBits >> part * 2) & 0x3];
    }
    return checksum;
}

int AppleGCRCodec::disk35SectorsPerTrack(int cylinder)
{
    return ZONE_SECTORS[zoneOf(cylinder)];
}

int AppleGCRCodec::disk35SectorsBefore(int cylinder)
{
    int count = 0;
    for (int before = 0; before < cylinder && before < DISK35_CYLINDERS; before++)
        count += ZONE_SECTORS[zoneOf(before)];
    return count;
}

uint32_t AppleGCRCodec::disk35TrackBits(int cylinder)
{
    return ZONE_BITS[zoneOf(cylinder)];
}

size_t AppleGCRCodec::disk35TrackBytes(int cylinder)
{
    return (disk35TrackBits(cylinder) + 7) / 8;
}

// The bytes are split into three streams, each byte exclusive-ored with a
// running three-byte checksum, then regrouped into 6-bit values: three
// values and a fourth carrying their top two bits.
void AppleGCRCodec::encodeDisk35Sector(const uint8_t *sector, uint8_t *encoded)
{
    constexpr int GROUPS = DISK35_SECTOR_TOTAL / 3; // 174, plus one short group
    uint8_t stream1[GROUPS + 1];
    uint8_t stream2[GROUPS + 1];
    uint8_t stream3[GROUPS + 1];
    const uint8_t *next = sector;
    uint32_t sum1 = 0, sum2 = 0, sum3 = 0;

    for (int group = 0;; group++)
    {
        sum1 = (sum1 & 0xff) << 1;
        if (sum1 & 0x100)
            sum1++;

        uint8_t value = *next++;
        sum3 += value;
        if (sum1 & 0x100)
        {
            sum3++;
            sum1 &= 0xff;
        }
        stream1[group] = (value ^ sum1) & 0xff;

        value = *next++;
        sum2 += value;
        if (sum3 > 0xff)
        {
            sum2++;
            sum3 &= 0xff;
        }
        stream2[group] = (value ^ sum3) & 0xff;

        if (next - sector == static_cast<ptrdiff_t>(DISK35_SECTOR_TOTAL))
            break;

        value = *next++;
        sum1 += value;
        if (sum2 > 0xff)
        {
            sum1++;
            sum2 &= 0xff;
        }
        stream3[group] = (value ^ sum2) & 0xff;
    }
    uint8_t topBits = ((sum1 & 0xc0) >> 6) | ((sum2 & 0xc0) >> 4) | ((sum3 & 0xc0) >> 2);
    stream3[GROUPS] = 0;

    for (int group = 0; group <= GROUPS; group++)
    {
        *encoded++ = ((stream1[group] & 0xc0) >> 2) | ((stream2[group] & 0xc0) >> 4)
                     | ((stream3[group] & 0xc0) >> 6);
        *encoded++ = stream1[group] & 0x3f;
        *encoded++ = stream2[group] & 0x3f;
        if (group != GROUPS)
            *encoded++ = stream3[group] & 0x3f;
    }

    *encoded++ = topBits & 0x3f;
    *encoded++ = sum3 & 0x3f;
    *encoded++ = sum2 & 0x3f;
    *encoded++ = sum1 & 0x3f;
}

success_is_true AppleGCRCodec::decodeDisk35Sector(const uint8_t *encoded, uint8_t *sector)
{
    constexpr int GROUPS = DISK35_SECTOR_TOTAL / 3;
    uint8_t stream1[GROUPS + 1], stream2[GROUPS + 1], stream3[GROUPS + 1];
    const uint8_t *next = encoded;

    for (int group = 0; group <= GROUPS; group++)
    {
        uint8_t topBits = *next++;
        uint8_t value1 = *next++;
        uint8_t value2 = *next++;
        uint8_t value3 = group != GROUPS ? *next++ : 0;
        stream1[group] = (value1 & 0x3f) | ((topBits << 2) & 0xc0);
        stream2[group] = (value2 & 0x3f) | ((topBits << 4) & 0xc0);
        stream3[group] = (value3 & 0x3f) | ((topBits << 6) & 0xc0);
    }

    uint32_t sum1 = 0, sum2 = 0, sum3 = 0;
    uint8_t *out = sector;
    for (int group = 0;; group++)
    {
        sum1 = (sum1 & 0xff) << 1;
        if (sum1 & 0x100)
            sum1++;
        uint8_t value = stream1[group] ^ sum1;
        sum3 += value;
        if (sum1 & 0x100)
        {
            sum3++;
            sum1 &= 0xff;
        }
        *out++ = value;

        value = stream2[group] ^ sum3;
        sum2 += value;
        if (sum3 > 0xff)
        {
            sum2++;
            sum3 &= 0xff;
        }
        *out++ = value;
        if (out - sector == static_cast<ptrdiff_t>(DISK35_SECTOR_TOTAL))
            break;

        value = stream3[group] ^ sum2;
        sum1 += value;
        if (sum2 > 0xff)
        {
            sum1++;
            sum2 &= 0xff;
        }
        *out++ = value;
    }
    uint8_t topBits = ((sum1 & 0xc0) >> 6) | ((sum2 & 0xc0) >> 4) | ((sum3 & 0xc0) >> 2);
    uint8_t stored4 = *next++, stored3 = *next++, stored2 = *next++, stored1 = *next++;
    RETURN_SUCCESS_IF(stored4 == (topBits & 0x3f) && stored3 == (sum3 & 0x3f)
                      && stored2 == (sum2 & 0x3f) && stored1 == (sum1 & 0x3f));
}

uint32_t AppleGCRCodec::encodeDisk35Track(const uint8_t *sectors, const uint8_t *tags,
                                          int cylinder, int side, uint8_t format,
                                          uint8_t *dest, size_t destSize)
{
    const int sectorCount = disk35SectorsPerTrack(cylinder);
    const uint32_t bitCount = disk35TrackBits(cylinder);
    const size_t byteCount = bitCount / 8;

    if (dest == nullptr || destSize < byteCount)
        return 0;

    memset(dest, 0, byteCount);
    BitWriter writer(dest, byteCount);

    int order[DISK35_MAX_SECTORS];
    sectorOrder(sectorCount, interleaveOf(format), order);

    uint8_t sector[DISK35_SECTOR_TOTAL];
    uint8_t encoded[DISK35_ENCODED_SECTOR];

    for (int slot = 0; slot < sectorCount; slot++)
    {
        int number = order[slot];

        uint8_t header[5];
        header[0] = cylinder & 0x3f;
        header[1] = static_cast<uint8_t>(number);
        header[2] = static_cast<uint8_t>(((side & 1) << 5) | ((cylinder >> 6) & 0x1f));
        header[3] = format;
        header[4] = header[0] ^ header[1] ^ header[2] ^ header[3];

        writeDisk35Sync(writer, SYNC_BEFORE_ADDRESS);
        writer.writeBytes(ADDRESS_MARK, sizeof(ADDRESS_MARK));
        for (uint8_t value : header)
            writer.writeByte(encode6and2(value));
        writer.writeBytes(DISK35_ADDRESS_EPILOGUE, sizeof(DISK35_ADDRESS_EPILOGUE));

        if (tags != nullptr)
            memcpy(sector, tags + number * DISK35_TAG_SIZE, DISK35_TAG_SIZE);
        else
            memset(sector, 0, DISK35_TAG_SIZE);
        memcpy(sector + DISK35_TAG_SIZE, sectors + number * DISK35_SECTOR_SIZE,
               DISK35_SECTOR_SIZE);
        encodeDisk35Sector(sector, encoded);

        writeDisk35Sync(writer, SYNC_BEFORE_DATA);
        writer.writeBytes(DATA_MARK, sizeof(DATA_MARK));
        writer.writeByte(encode6and2(static_cast<uint8_t>(number)));
        for (uint8_t value : encoded)
            writer.writeByte(encode6and2(value));
        writer.writeBytes(DISK35_DATA_EPILOGUE, sizeof(DISK35_DATA_EPILOGUE));
    }

    // Sync fills the rest of the track; whole groups keep the 10-bit framing,
    // and any odd bytes left over are all ones.
    while (writer.position() / 8 + sizeof(DISK35_SYNC) <= byteCount)
        writeDisk35Sync(writer, 1);

    if (writer.position() / 8 > byteCount)
        return 0;
    memset(dest + writer.position() / 8, 0xff, byteCount - writer.position() / 8);
    return bitCount;
}

success_is_true AppleGCRCodec::patchDisk35Sector(uint8_t *track, size_t trackSize,
                                                 int cylinder, uint8_t format, int sector,
                                                 const uint8_t *sectorData)
{
    size_t offset = sectorDataOffset(cylinder, format, sector);
    if (track == nullptr || offset == 0 || offset + DISK35_ENCODED_SECTOR > trackSize)
        RETURN_ERROR_AS_FALSE();

    uint8_t encoded[DISK35_ENCODED_SECTOR];
    encodeDisk35Sector(sectorData, encoded);
    for (size_t idx = 0; idx < DISK35_ENCODED_SECTOR; idx++)
        track[offset + idx] = encode6and2(encoded[idx]);
    RETURN_SUCCESS_AS_TRUE();
}

int AppleGCRCodec::decodeDisk35Write(const uint8_t *bits, uint32_t bitCount,
                                     Disk35WrittenSector *found, int maxFound)
{
    int foundCount = 0;
    bool haveAddress = false;
    int addressCylinder = -1, addressSide = -1, addressSector = -1;
    uint8_t addressFormat = 0;
    uint8_t bytes[1 + DISK35_ENCODED_SECTOR];
    uint8_t encoded[DISK35_ENCODED_SECTOR];

    if (bits == nullptr || bitCount < 24)
        return 0;

    for (uint32_t position = 0; position + 24 <= bitCount && foundCount < maxFound;)
    {
        readBytesAt(bits, bitCount, position, bytes, 3);
        if (!(bytes[0] == 0xd5 && bytes[1] == 0xaa))
        {
            position++;
            continue;
        }

        if (bytes[2] == ADDRESS_MARK[2])
        {
            // cylinder low, sector, side and cylinder high, format, checksum
            readBytesAt(bits, bitCount, position + 24, bytes, 5);
            int header[5];
            bool valid = true;
            for (int idx = 0; idx < 5; idx++)
            {
                header[idx] = decode6and2(bytes[idx]);
                if (header[idx] < 0)
                    valid = false;
            }
            if (valid && (header[0] ^ header[1] ^ header[2] ^ header[3]) == header[4])
            {
                addressCylinder = header[0] | ((header[2] & 0x1f) << 6);
                addressSide = (header[2] >> 5) & 1;
                addressSector = header[1];
                addressFormat = static_cast<uint8_t>(header[3]);
                haveAddress = true;
                position += 24 + 5 * 8;
                continue;
            }
            position++;
            continue;
        }

        if (bytes[2] == DATA_MARK[2])
        {
            // the sector number, then its encoded data
            readBytesAt(bits, bitCount, position + 24, bytes, 1 + DISK35_ENCODED_SECTOR);
            int number = decode6and2(bytes[0]);
            bool valid = number >= 0 && number < DISK35_MAX_SECTORS;
            for (size_t idx = 0; idx < DISK35_ENCODED_SECTOR && valid; idx++)
            {
                int value = decode6and2(bytes[1 + idx]);
                if (value < 0)
                    valid = false;
                else
                    encoded[idx] = static_cast<uint8_t>(value);
            }
            if (!valid)
            {
                position++;
                continue;
            }
            Disk35WrittenSector &written = found[foundCount++];
            written.sector = number;
            written.checksumOK = decodeDisk35Sector(encoded, written.data).is_success();
            if (haveAddress && addressSector == number)
            {
                written.cylinder = addressCylinder;
                written.side = addressSide;
                written.format = addressFormat;
            }
            else
            {
                written.cylinder = -1;
                written.side = -1;
                written.format = 0;
            }
            haveAddress = false;
            position += 24 + (1 + DISK35_ENCODED_SECTOR) * 8;
            continue;
        }

        position++;
    }
    return foundCount;
}
