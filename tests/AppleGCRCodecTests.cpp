#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstring>
#include <vector>

#include "disk/AppleGCRCodec.h"

namespace
{

using Bytes = std::vector<uint8_t>;

// The image sector behind each Disk II sector number
const int DOS_ORDER[16] = {0, 7, 14, 6, 13, 5, 12, 4, 11, 3, 10, 2, 9, 1, 8, 15};
const int PRODOS_ORDER[16] = {0, 8, 1, 9, 2, 10, 3, 11, 4, 12, 5, 13, 6, 14, 7, 15};

Bytes pattern(size_t size, unsigned seed)
{
  Bytes data(size);
  for (size_t idx = 0; idx < size; idx++)
    data[idx] = static_cast<uint8_t>((idx * 7 + seed) ^ (idx >> 9) ^ (idx >> 13));
  return data;
}

// count bytes from a circular bitstream, starting at any bit
Bytes bytesAt(const uint8_t *bits, uint32_t bitCount, uint32_t position, size_t count)
{
  Bytes out(count);
  for (size_t idx = 0; idx < count; idx++)
    for (int bit = 0; bit < 8; bit++)
    {
      uint32_t at = (position + idx * 8 + bit) % bitCount;
      out[idx] = static_cast<uint8_t>((out[idx] << 1) | ((bits[at / 8] >> (7 - at % 8)) & 1));
    }
  return out;
}

bool isMark(const Bytes &bytes, uint8_t last)
{
  return bytes[0] == 0xd5 && bytes[1] == 0xaa && bytes[2] == last;
}

// ---- Disk II ----

struct Disk2Sector
{
  int track, sector;
  bool checksumOK;
  Bytes data;
};

// Reads a track the way DOS does: a byte starts at the first set bit after
// the last byte, so sync bytes' extra zeros fall away.
Bytes disk2Nibbles(const uint8_t *bits, uint32_t bitCount)
{
  Bytes nibbles;
  uint8_t value = 0;
  for (uint32_t at = 0; at < bitCount; at++)
  {
    value = static_cast<uint8_t>((value << 1) | ((bits[at / 8] >> (7 - at % 8)) & 1));
    if (value & 0x80)
    {
      nibbles.push_back(value);
      value = 0;
    }
  }
  return nibbles;
}

std::vector<Disk2Sector> disk2Sectors(const uint8_t *bits, uint32_t bitCount)
{
  Bytes stream = disk2Nibbles(bits, bitCount);
  std::vector<Disk2Sector> found;
  Disk2Sector current{};
  auto fourAndFour = [&](size_t at) { return ((stream[at] << 1) | 1) & stream[at + 1]; };
  for (size_t idx = 0; idx + 3 <= stream.size(); idx++)
  {
    if (stream[idx] != 0xd5 || stream[idx + 1] != 0xaa)
      continue;
    if (stream[idx + 2] == 0x96 && idx + 11 <= stream.size())
      current = {fourAndFour(idx + 5), fourAndFour(idx + 7), false, {}};
    else if (stream[idx + 2] == 0xad && idx + 3 + 343 <= stream.size())
    {
      uint8_t decoded[AppleGCRCodec::DISK2_ENCODED_SECTOR];
      uint16_t checksum = AppleGCRCodec::decodeDisk2Sector(decoded, &stream[idx + 3]);
      current.checksumOK = (checksum >> 8) == (checksum & 0xff);
      current.data.assign(decoded, decoded + AppleGCRCodec::DISK2_SECTOR_SIZE);
      found.push_back(current);
    }
  }
  return found;
}

// ---- 3.5" ----

constexpr uint8_t DISK35_SYNC[6] = {0xff, 0x3f, 0xcf, 0xf3, 0xfc, 0xff};

struct Disk35Disk
{
  Bytes image;
  int sides;
  uint8_t format;

  explicit Disk35Disk(int sideCount) : sides(sideCount)
  {
    image = pattern(sides == 2 ? AppleGCRCodec::DISK35_800K_BYTES
                               : AppleGCRCodec::DISK35_400K_BYTES, 0);
    format = sides == 2 ? AppleGCRCodec::DISK35_FORMAT_DOUBLE_SIDED
                        : AppleGCRCodec::DISK35_FORMAT_SINGLE_SIDED;
  }

  // For each cylinder, side 0's sectors and then side 1's
  const uint8_t *track(int cylinder, int side) const
  {
    size_t first =
        static_cast<size_t>(AppleGCRCodec::disk35SectorsBefore(cylinder)) * sides
        + static_cast<size_t>(side) * AppleGCRCodec::disk35SectorsPerTrack(cylinder);
    return image.data() + first * AppleGCRCodec::DISK35_SECTOR_SIZE;
  }
};

// Decodes every sector of an encoded track with its own mark search and
// checks each against expected. Returns the sectors found intact.
int decodeDisk35Track(const uint8_t *bits, uint32_t bitCount, int cylinder, int side,
                      const uint8_t *expected)
{
  const int sectorCount = AppleGCRCodec::disk35SectorsPerTrack(cylinder);
  std::vector<bool> found(sectorCount, false);

  for (uint32_t position = 0; position < bitCount; position++)
  {
    if (!isMark(bytesAt(bits, bitCount, position, 3), 0x96))
      continue;

    Bytes field = bytesAt(bits, bitCount, position + 24, 7);
    int header[5];
    for (int idx = 0; idx < 5; idx++)
    {
      header[idx] = AppleGCRCodec::decode6and2(field[idx]);
      REQUIRE(header[idx] >= 0);
    }
    REQUIRE((header[0] ^ header[1] ^ header[2] ^ header[3]) == header[4]);
    CHECK(field[5] == 0xde);
    CHECK(field[6] == 0xaa);
    int sector = header[1];
    REQUIRE((header[0] | ((header[2] & 1) << 6)) == cylinder);
    REQUIRE(((header[2] >> 5) & 1) == side);
    REQUIRE(sector < sectorCount);

    uint32_t dataStart = 0;
    for (uint32_t search = position + 24 + 7 * 8; search < position + 24 + 107 * 8; search++)
      if (isMark(bytesAt(bits, bitCount, search, 3), 0xad))
      {
        dataStart = search + 24;
        break;
      }
    REQUIRE(dataStart != 0);

    Bytes data =
        bytesAt(bits, bitCount, dataStart, 1 + AppleGCRCodec::DISK35_ENCODED_SECTOR + 2);
    REQUIRE(AppleGCRCodec::decode6and2(data[0]) == sector);
    uint8_t encoded[AppleGCRCodec::DISK35_ENCODED_SECTOR];
    for (size_t idx = 0; idx < AppleGCRCodec::DISK35_ENCODED_SECTOR; idx++)
    {
      int value = AppleGCRCodec::decode6and2(data[1 + idx]);
      REQUIRE(value >= 0);
      encoded[idx] = static_cast<uint8_t>(value);
    }
    CHECK(data[1 + AppleGCRCodec::DISK35_ENCODED_SECTOR] == 0xde);
    CHECK(data[2 + AppleGCRCodec::DISK35_ENCODED_SECTOR] == 0xaa);

    uint8_t decoded[AppleGCRCodec::DISK35_SECTOR_TOTAL];
    REQUIRE(AppleGCRCodec::decodeDisk35Sector(encoded, decoded).is_success());
    REQUIRE(memcmp(decoded + AppleGCRCodec::DISK35_TAG_SIZE,
                   expected + sector * AppleGCRCodec::DISK35_SECTOR_SIZE,
                   AppleGCRCodec::DISK35_SECTOR_SIZE) == 0);
    found[sector] = true;
    position += 24;
  }

  int foundCount = 0;
  for (bool present : found)
    foundCount += present;
  return foundCount;
}

void appendBits(Bytes &bits, uint32_t &bitCount, const uint8_t *values, size_t count)
{
  for (size_t idx = 0; idx < count; idx++)
    for (int bit = 0; bit < 8; bit++)
    {
      if (bitCount / 8 >= bits.size())
        bits.push_back(0);
      if ((values[idx] >> (7 - bit)) & 1)
        bits[bitCount / 8] |= 0x80 >> (bitCount % 8);
      bitCount++;
    }
}

void appendZeros(Bytes &bits, uint32_t &bitCount, unsigned count)
{
  bitCount += count;
  bits.resize((bitCount + 7) / 8, 0);
}

void appendNibble(Bytes &bits, uint32_t &bitCount, uint8_t value)
{
  uint8_t nibble = AppleGCRCodec::encode6and2(value);
  appendBits(bits, bitCount, &nibble, 1);
}

// What the computer puts on the write line for one sector, optionally with
// an address field first, after lead zero bits so the marks land at odd
// alignments.
Bytes disk35Write(uint32_t &bitCount, unsigned lead, bool withAddress, int cylinder, int side,
                  int sector, uint8_t format, const uint8_t *sectorData)
{
  constexpr uint8_t ADDRESS_MARK[3] = {0xd5, 0xaa, 0x96};
  constexpr uint8_t ADDRESS_EPILOGUE[4] = {0xde, 0xaa, 0xff, 0xff};
  constexpr uint8_t DATA_MARK[3] = {0xd5, 0xaa, 0xad};
  constexpr uint8_t DATA_EPILOGUE[3] = {0xde, 0xaa, 0xff};

  Bytes bits;
  bitCount = 0;
  appendZeros(bits, bitCount, lead);
  if (withAddress)
  {
    uint8_t header[5] = {static_cast<uint8_t>(cylinder & 0x3f), static_cast<uint8_t>(sector),
                         static_cast<uint8_t>(((side & 1) << 5) | ((cylinder >> 6) & 0x1f)),
                         format, 0};
    header[4] = header[0] ^ header[1] ^ header[2] ^ header[3];
    for (int group = 0; group < 5; group++)
      appendBits(bits, bitCount, DISK35_SYNC, sizeof(DISK35_SYNC));
    appendBits(bits, bitCount, ADDRESS_MARK, sizeof(ADDRESS_MARK));
    for (uint8_t value : header)
      appendNibble(bits, bitCount, value);
    appendBits(bits, bitCount, ADDRESS_EPILOGUE, sizeof(ADDRESS_EPILOGUE));
  }
  for (int group = 0; group < 5; group++)
    appendBits(bits, bitCount, DISK35_SYNC, sizeof(DISK35_SYNC));
  appendBits(bits, bitCount, DATA_MARK, sizeof(DATA_MARK));
  appendNibble(bits, bitCount, static_cast<uint8_t>(sector));
  uint8_t encoded[AppleGCRCodec::DISK35_ENCODED_SECTOR];
  AppleGCRCodec::encodeDisk35Sector(sectorData, encoded);
  for (uint8_t value : encoded)
    appendNibble(bits, bitCount, value);
  appendBits(bits, bitCount, DATA_EPILOGUE, sizeof(DATA_EPILOGUE));
  appendZeros(bits, bitCount, 40);
  return bits;
}

} // namespace

TEST_CASE("every 6-and-2 code decodes back to its value, and nothing else decodes")
{
  int codes = 0;
  for (int diskByte = 0; diskByte < 256; diskByte++)
  {
    int value = AppleGCRCodec::decode6and2(static_cast<uint8_t>(diskByte));
    if (value < 0)
      continue;
    codes++;
    CHECK(AppleGCRCodec::encode6and2(static_cast<uint8_t>(value)) == diskByte);
  }
  CHECK(codes == 64);
}

TEST_CASE("a Disk II track decodes back to its 16 sectors in the file's order")
{
  for (bool prodosOrder : {false, true})
  {
    CAPTURE(prodosOrder);
    const int *order = prodosOrder ? PRODOS_ORDER : DOS_ORDER;
    for (uint8_t track : {0, 17, 34})
    {
      CAPTURE(static_cast<int>(track));
      Bytes sectors = pattern(16 * AppleGCRCodec::DISK2_SECTOR_SIZE, track);
      Bytes bits(AppleGCRCodec::DISK2_TRACK_BYTES, 0);
      uint32_t bitCount = AppleGCRCodec::encodeDisk2Track(bits.data(), sectors.data(), track,
                                                           prodosOrder);
      REQUIRE(bitCount > 0);
      REQUIRE(bitCount <= AppleGCRCodec::DISK2_TRACK_BYTES * 8);

      std::vector<Disk2Sector> found = disk2Sectors(bits.data(), bitCount);
      REQUIRE(found.size() == 16);
      for (int sector = 0; sector < 16; sector++)
      {
        CAPTURE(sector);
        CHECK(found[sector].track == track);
        CHECK(found[sector].sector == sector);
        CHECK(found[sector].checksumOK);
        const uint8_t *stored = &sectors[order[sector] * AppleGCRCodec::DISK2_SECTOR_SIZE];
        CHECK(memcmp(found[sector].data.data(), stored, AppleGCRCodec::DISK2_SECTOR_SIZE)
              == 0);
      }
    }
  }
}

TEST_CASE("a damaged Disk II data field fails its checksum")
{
  Bytes sectors = pattern(16 * AppleGCRCodec::DISK2_SECTOR_SIZE, 3);
  Bytes bits(AppleGCRCodec::DISK2_TRACK_BYTES, 0);
  uint32_t bitCount = AppleGCRCodec::encodeDisk2Track(bits.data(), sectors.data(), 5, false);
  Bytes stream = disk2Nibbles(bits.data(), bitCount);

  for (size_t idx = 0; idx + 3 < stream.size(); idx++)
    if (stream[idx] == 0xd5 && stream[idx + 1] == 0xaa && stream[idx + 2] == 0xad)
    {
      // swap one valid code for another so only the checksum can tell
      stream[idx + 100] = stream[idx + 100] == 0x96 ? 0x97 : 0x96;
      uint8_t decoded[AppleGCRCodec::DISK2_ENCODED_SECTOR];
      uint16_t checksum = AppleGCRCodec::decodeDisk2Sector(decoded, &stream[idx + 3]);
      CHECK((checksum >> 8) != (checksum & 0xff));
      return;
    }
  FAIL("no data field found");
}

TEST_CASE("every 3.5\" track decodes back to its sectors")
{
  for (int sides : {1, 2})
  {
    CAPTURE(sides);
    Disk35Disk disk(sides);
    int total = 0;
    for (int cylinder = 0; cylinder < AppleGCRCodec::DISK35_CYLINDERS; cylinder++)
    {
      Bytes bits(AppleGCRCodec::disk35TrackBytes(cylinder));
      for (int side = 0; side < sides; side++)
      {
        CAPTURE(cylinder);
        CAPTURE(side);
        uint32_t bitCount = AppleGCRCodec::encodeDisk35Track(
            disk.track(cylinder, side), nullptr, cylinder, side, disk.format, bits.data(),
            bits.size());
        REQUIRE(bitCount == AppleGCRCodec::disk35TrackBits(cylinder));
        int found = decodeDisk35Track(bits.data(), bitCount, cylinder, side,
                                      disk.track(cylinder, side));
        CHECK(found == AppleGCRCodec::disk35SectorsPerTrack(cylinder));
        total += found;
      }
    }
    CHECK(total
          == AppleGCRCodec::disk35SectorsBefore(AppleGCRCodec::DISK35_CYLINDERS) * sides);
  }
}

TEST_CASE("a 3.5\" track that doesn't fit isn't encoded")
{
  Disk35Disk disk(2);
  Bytes bits(AppleGCRCodec::disk35TrackBytes(0) - 1);
  CHECK(AppleGCRCodec::encodeDisk35Track(disk.track(0, 0), nullptr, 0, 0, disk.format,
                                         bits.data(), bits.size())
        == 0);
}

TEST_CASE("a written 3.5\" sector is found at every bit alignment")
{
  const int cylinder = 37, sector = 5;
  for (int sides : {1, 2})
  {
    CAPTURE(sides);
    Disk35Disk disk(sides);
    const int side = sides - 1;
    Bytes written = pattern(AppleGCRCodec::DISK35_SECTOR_TOTAL, 0xa5);

    for (unsigned lead = 0; lead < 16; lead++)
      for (bool withAddress : {false, true})
      {
        CAPTURE(lead);
        CAPTURE(withAddress);
        uint32_t bitCount;
        Bytes bits = disk35Write(bitCount, lead, withAddress, cylinder, side, sector,
                                 disk.format, written.data());
        AppleGCRCodec::Disk35WrittenSector found[4];
        REQUIRE(AppleGCRCodec::decodeDisk35Write(bits.data(), bitCount, found, 4) == 1);
        CHECK(found[0].sector == sector);
        CHECK(found[0].checksumOK);
        CHECK(memcmp(found[0].data, written.data(), written.size()) == 0);
        CHECK(found[0].cylinder == (withAddress ? cylinder : -1));
        CHECK(found[0].side == (withAddress ? side : -1));
        CHECK(found[0].format == (withAddress ? disk.format : 0));
      }
  }
}

TEST_CASE("a damaged written 3.5\" sector fails its checksum")
{
  Disk35Disk disk(2);
  Bytes written = pattern(AppleGCRCodec::DISK35_SECTOR_TOTAL, 0xa5);
  uint32_t bitCount;
  Bytes bits = disk35Write(bitCount, 3, false, 37, 1, 5, disk.format, written.data());
  bits[bits.size() / 2] ^= 0x10;

  AppleGCRCodec::Disk35WrittenSector found[4];
  int count = AppleGCRCodec::decodeDisk35Write(bits.data(), bitCount, found, 4);
  CHECK_FALSE((count == 1 && found[0].checksumOK));
}

TEST_CASE("a patched 3.5\" sector reads back and leaves the rest of the track intact")
{
  const int cylinder = 37, sector = 5;
  Disk35Disk disk(2);
  const int sectorCount = AppleGCRCodec::disk35SectorsPerTrack(cylinder);
  Bytes sectors(disk.track(cylinder, 1),
                disk.track(cylinder, 1) + sectorCount * AppleGCRCodec::DISK35_SECTOR_SIZE);
  Bytes written = pattern(AppleGCRCodec::DISK35_SECTOR_TOTAL, 0xa5);

  Bytes bits(AppleGCRCodec::disk35TrackBytes(cylinder));
  uint32_t bitCount = AppleGCRCodec::encodeDisk35Track(sectors.data(), nullptr, cylinder, 1,
                                                       disk.format, bits.data(), bits.size());
  REQUIRE(AppleGCRCodec::patchDisk35Sector(bits.data(), bits.size(), cylinder, disk.format,
                                           sector, written.data())
              .is_success());

  memcpy(&sectors[sector * AppleGCRCodec::DISK35_SECTOR_SIZE],
         written.data() + AppleGCRCodec::DISK35_TAG_SIZE, AppleGCRCodec::DISK35_SECTOR_SIZE);
  CHECK(decodeDisk35Track(bits.data(), bitCount, cylinder, 1, sectors.data()) == sectorCount);
}

TEST_CASE("a sector that isn't on the track can't be patched")
{
  Disk35Disk disk(2);
  const int cylinder = 70; // eight sectors
  Bytes bits(AppleGCRCodec::disk35TrackBytes(cylinder));
  AppleGCRCodec::encodeDisk35Track(disk.track(cylinder, 0), nullptr, cylinder, 0, disk.format,
                                   bits.data(), bits.size());
  Bytes written(AppleGCRCodec::DISK35_SECTOR_TOTAL, 0);
  CHECK(AppleGCRCodec::patchDisk35Sector(bits.data(), bits.size(), cylinder, disk.format, 8,
                                         written.data())
            .is_error());
}
