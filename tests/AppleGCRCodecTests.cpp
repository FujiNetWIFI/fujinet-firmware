#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "disk/AppleGCRCodec.h"

namespace
{

using Bytes = std::vector<uint8_t>;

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
      uint32_t bitIndex = (position + idx * 8 + bit) % bitCount;
      out[idx] = static_cast<uint8_t>((out[idx] << 1)
                                      | ((bits[bitIndex / 8] >> (7 - bitIndex % 8)) & 1));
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
  success_is_true checksum{false};
  Bytes data;
};

// Reads a track the way DOS does: a byte starts at the first set bit after
// the last byte, so sync bytes' extra zeros fall away.
Bytes disk2Nibbles(const uint8_t *bits, uint32_t bitCount)
{
  Bytes nibbles;
  uint8_t value = 0;
  for (uint32_t bitIndex = 0; bitIndex < bitCount; bitIndex++)
  {
    value = static_cast<uint8_t>((value << 1)
                                 | ((bits[bitIndex / 8] >> (7 - bitIndex % 8)) & 1));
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
  auto fourAndFour = [&](size_t offset)
  { return ((stream[offset] << 1) | 1) & stream[offset + 1]; };
  for (size_t idx = 0; idx + 3 <= stream.size(); idx++)
  {
    if (stream[idx] != 0xd5 || stream[idx + 1] != 0xaa)
      continue;
    if (stream[idx + 2] == 0x96 && idx + 11 <= stream.size())
      current = {fourAndFour(idx + 5), fourAndFour(idx + 7), success_is_true(false), {}};
    else if (stream[idx + 2] == 0xad && idx + 3 + 343 <= stream.size())
    {
      uint8_t decoded[AppleGCRCodec::DISK2_ENCODED_SECTOR];
      current.checksum = AppleGCRCodec::decodeDisk2Sector(decoded, &stream[idx + 3]);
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

// A bitstream as the computer writes it
struct Capture
{
  Bytes bits;
  uint32_t bitCount = 0;

  void append(const uint8_t *values, size_t count)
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

  void appendZeros(unsigned count)
  {
    bitCount += count;
    bits.resize((bitCount + 7) / 8, 0);
  }

  void appendNibble(uint8_t value)
  {
    uint8_t nibble = AppleGCRCodec::encode6and2(value);
    append(&nibble, 1);
  }

  void appendSync()
  {
    for (int group = 0; group < 5; group++)
      append(DISK35_SYNC, sizeof(DISK35_SYNC));
  }

  void appendAddressField(int cylinder, int side, int sector, uint8_t format)
  {
    constexpr uint8_t ADDRESS_MARK[3] = {0xd5, 0xaa, 0x96};
    constexpr uint8_t ADDRESS_EPILOGUE[4] = {0xde, 0xaa, 0xff, 0xff};
    uint8_t header[5] = {static_cast<uint8_t>(cylinder & 0x3f), static_cast<uint8_t>(sector),
                         static_cast<uint8_t>(((side & 1) << 5) | ((cylinder >> 6) & 0x1f)),
                         format, 0};
    header[4] = header[0] ^ header[1] ^ header[2] ^ header[3];
    appendSync();
    append(ADDRESS_MARK, sizeof(ADDRESS_MARK));
    for (uint8_t value : header)
      appendNibble(value);
    append(ADDRESS_EPILOGUE, sizeof(ADDRESS_EPILOGUE));
  }

  void appendDataField(int sector, const uint8_t *sectorData)
  {
    constexpr uint8_t DATA_MARK[3] = {0xd5, 0xaa, 0xad};
    constexpr uint8_t DATA_EPILOGUE[3] = {0xde, 0xaa, 0xff};
    appendSync();
    append(DATA_MARK, sizeof(DATA_MARK));
    appendNibble(static_cast<uint8_t>(sector));
    uint8_t encoded[AppleGCRCodec::DISK35_ENCODED_SECTOR];
    AppleGCRCodec::encodeDisk35Sector(sectorData, encoded);
    for (uint8_t value : encoded)
      appendNibble(value);
    append(DATA_EPILOGUE, sizeof(DATA_EPILOGUE));
    appendZeros(40);
  }
};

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

TEST_CASE("a Disk II track decodes back to its 16 sectors in order")
{
  for (uint8_t track : {0, 17, 34})
  {
    CAPTURE(static_cast<int>(track));
    Bytes sectors =
        pattern(AppleGCRCodec::DISK2_SECTORS * AppleGCRCodec::DISK2_SECTOR_SIZE, track);
    Bytes bits(AppleGCRCodec::DISK2_TRACK_BYTES, 0);
    uint32_t bitCount = AppleGCRCodec::encodeDisk2Track(bits.data(), sectors.data(), track);
    REQUIRE(bitCount > 0);
    REQUIRE(bitCount <= AppleGCRCodec::DISK2_TRACK_BYTES * 8);

    std::vector<Disk2Sector> found = disk2Sectors(bits.data(), bitCount);
    REQUIRE(found.size() == AppleGCRCodec::DISK2_SECTORS);
    for (int sector = 0; sector < AppleGCRCodec::DISK2_SECTORS; sector++)
    {
      CAPTURE(sector);
      CHECK(found[sector].track == track);
      CHECK(found[sector].sector == sector);
      CHECK(found[sector].checksum.is_success());
      const uint8_t *stored = &sectors[sector * AppleGCRCodec::DISK2_SECTOR_SIZE];
      CHECK(memcmp(found[sector].data.data(), stored, AppleGCRCodec::DISK2_SECTOR_SIZE) == 0);
    }
  }
}

TEST_CASE("a damaged Disk II data field fails its checksum")
{
  Bytes sectors = pattern(16 * AppleGCRCodec::DISK2_SECTOR_SIZE, 3);
  Bytes bits(AppleGCRCodec::DISK2_TRACK_BYTES, 0);
  uint32_t bitCount = AppleGCRCodec::encodeDisk2Track(bits.data(), sectors.data(), 5);
  Bytes stream = disk2Nibbles(bits.data(), bitCount);

  for (size_t idx = 0; idx + 3 < stream.size(); idx++)
    if (stream[idx] == 0xd5 && stream[idx + 1] == 0xaa && stream[idx + 2] == 0xad)
    {
      // swap one valid code for another so only the checksum can tell
      stream[idx + 100] = stream[idx + 100] == 0x96 ? 0x97 : 0x96;
      uint8_t decoded[AppleGCRCodec::DISK2_ENCODED_SECTOR];
      CHECK(AppleGCRCodec::decodeDisk2Sector(decoded, &stream[idx + 3]).is_error());
      return;
    }
  FAIL("no data field found");
}

namespace
{

// Where a track encodeDisk2Track() lays out puts each sector: 16 sync bytes of
// 10 bits, then for each sector a 14-byte address field, 7 sync bytes, a
// 349-byte data field, and 16 sync bytes
constexpr size_t DISK2_LEAD_BITS = 16 * 10;
constexpr size_t DISK2_SLOT_BITS = 14 * 8 + 7 * 10 + 349 * 8 + 16 * 10;

// The disk bytes the computer writes for one sector of an encoded track: a few
// sync bytes, then the data field with its marks
Bytes disk2Write(const Bytes &sectors, int sector)
{
  Bytes bits(AppleGCRCodec::DISK2_TRACK_BYTES, 0);
  uint32_t bitCount = AppleGCRCodec::encodeDisk2Track(bits.data(), sectors.data(), 9);
  Bytes stream = disk2Nibbles(bits.data(), bitCount);
  int seen = 0;
  for (size_t idx = 0; idx + 349 <= stream.size(); idx++)
    if (isMark(Bytes(stream.begin() + idx, stream.begin() + idx + 3), 0xad)
        && seen++ == sector)
    {
      Bytes written(4 + 349, 0xff);
      std::copy(stream.begin() + idx, stream.begin() + idx + 349, written.begin() + 4);
      return written;
    }
  FAIL("no data field for sector " << sector);
  return {};
}

} // namespace

TEST_CASE("a written Disk II sector is the one whose place the write started in")
{
  Bytes sectors =
      pattern(AppleGCRCodec::DISK2_SECTORS * AppleGCRCodec::DISK2_SECTOR_SIZE, 4);
  for (int sector = 0; sector < AppleGCRCodec::DISK2_SECTORS; sector++)
  {
    CAPTURE(sector);
    Bytes written = disk2Write(sectors, sector);
    size_t slotStart = DISK2_LEAD_BITS + sector * DISK2_SLOT_BITS;
    for (size_t trackBegin :
         {slotStart, slotStart + 14 * 8 + 30, slotStart + DISK2_SLOT_BITS - 1})
    {
      CAPTURE(trackBegin);
      AppleGCRCodec::Disk2WrittenSector found;
      REQUIRE(AppleGCRCodec::decodeDisk2Write(written.data(), written.size(), trackBegin,
                                              found)
                  .is_success());
      CHECK(found.sector == sector);
      CHECK(found.checksum.is_success());
      CHECK(memcmp(found.data, &sectors[sector * AppleGCRCodec::DISK2_SECTOR_SIZE],
                   AppleGCRCodec::DISK2_SECTOR_SIZE)
            == 0);
    }
  }
}

TEST_CASE("a Disk II write with no data mark, or a data field cut short, isn't decoded")
{
  Bytes sectors =
      pattern(AppleGCRCodec::DISK2_SECTORS * AppleGCRCodec::DISK2_SECTOR_SIZE, 4);
  Bytes written = disk2Write(sectors, 2);
  AppleGCRCodec::Disk2WrittenSector found;

  SUBCASE("no data mark")
  {
    written[4 + 2] = 0x96;
  }
  SUBCASE("cut short")
  {
    written.erase(written.begin() + 100);
  }
  CHECK(AppleGCRCodec::decodeDisk2Write(written.data(), written.size(), DISK2_LEAD_BITS,
                                         found)
            .is_error());
}

TEST_CASE("a written Disk II sector with a bad checksum is decoded and says so")
{
  Bytes sectors =
      pattern(AppleGCRCodec::DISK2_SECTORS * AppleGCRCodec::DISK2_SECTOR_SIZE, 4);
  Bytes written = disk2Write(sectors, 0);
  // the checksum is the last byte of the data field, before its epilogue
  size_t checksum = written.size() - 4;
  written[checksum] = written[checksum] == 0x96 ? 0x97 : 0x96;

  AppleGCRCodec::Disk2WrittenSector found;
  REQUIRE(AppleGCRCodec::decodeDisk2Write(written.data(), written.size(), DISK2_LEAD_BITS,
                                          found)
              .is_success());
  CHECK(found.checksum.is_error());
  CHECK(memcmp(found.data, sectors.data(), AppleGCRCodec::DISK2_SECTOR_SIZE) == 0);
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
  const Disk35Disk disk(2);
  const Bytes written = pattern(AppleGCRCodec::DISK35_SECTOR_TOTAL, 0xa5);

  for (unsigned lead = 0; lead < 16; lead++)
  {
    CAPTURE(lead);
    Capture capture;
    capture.appendZeros(lead);
    AppleGCRCodec::Disk35WrittenSector found[4];

    SUBCASE("with no address field it has no cylinder or side")
    {
      capture.appendDataField(sector, written.data());
      REQUIRE(AppleGCRCodec::decodeDisk35Write(capture.bits.data(), capture.bitCount, found,
                                               4)
              == 1);
      CHECK(found[0].cylinder == -1);
      CHECK(found[0].side == -1);
      CHECK(found[0].format == 0);
    }
    SUBCASE("after its address field it has that field's cylinder and side")
    {
      capture.appendAddressField(cylinder, 1, sector, disk.format);
      capture.appendDataField(sector, written.data());
      REQUIRE(AppleGCRCodec::decodeDisk35Write(capture.bits.data(), capture.bitCount, found,
                                               4)
              == 1);
      CHECK(found[0].cylinder == cylinder);
      CHECK(found[0].side == 1);
      CHECK(found[0].format == disk.format);
    }
    CHECK(found[0].sector == sector);
    CHECK(found[0].checksum.is_success());
    CHECK(memcmp(found[0].data, written.data(), written.size()) == 0);
  }
}

TEST_CASE("a damaged written 3.5\" sector fails its checksum")
{
  Bytes written = pattern(AppleGCRCodec::DISK35_SECTOR_TOTAL, 0xa5);
  Capture capture;
  capture.appendZeros(3);
  capture.appendDataField(5, written.data());
  capture.bits[capture.bits.size() / 2] ^= 0x10;

  AppleGCRCodec::Disk35WrittenSector found[4];
  int count =
      AppleGCRCodec::decodeDisk35Write(capture.bits.data(), capture.bitCount, found, 4);
  CHECK_FALSE((count == 1 && found[0].checksum.is_success()));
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

TEST_CASE("the read latch skips zero bits between disk bytes")
{
  // 0xd5, two zero bits, 0xaa, one zero bit, then 0x96
  const Bytes bits = {0xd5, 0x2a, 0x92, 0xc0};
  Bytes latched(4, 0);
  CHECK(AppleGCRCodec::latchBytes(bits.data(), 27, latched.data(), latched.size()) == 3);
  CHECK(latched[0] == 0xd5);
  CHECK(latched[1] == 0xaa);
  CHECK(latched[2] == 0x96);
}
