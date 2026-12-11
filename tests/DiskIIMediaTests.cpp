#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "mediaTypeDSK.h"
#include "disk/AppleGCRCodec.h"

namespace
{

constexpr size_t SECTOR_SIZE = 256;
constexpr size_t SECTORS_PER_TRACK = 16;
constexpr size_t TRACK_SIZE = SECTORS_PER_TRACK * SECTOR_SIZE;
constexpr size_t WOZ_TRACK_BYTES = 6646;

// The image sector behind each sector number on the disk.
const int DOS_ORDER[16] = {0, 7, 14, 6, 13, 5, 12, 4, 11, 3, 10, 2, 9, 1, 8, 15};
const int PRODOS_ORDER[16] = {0, 8, 1, 9, 2, 10, 3, 11, 4, 12, 5, 13, 6, 14, 7, 15};

using Bytes = std::vector<uint8_t>;

struct Track
{
  Bytes data;
  uint32_t bits;
};

// What iwmDisk2 asks of its media. The test cases reach it only through here.
class DiskIIImage
{
public:
  DiskIIImage(const Bytes &image, mediatype_t type, const char *mode = "w+b")
  {
    _file = fopen(_path, "wb");
    REQUIRE(_file != nullptr);
    fwrite(image.data(), 1, image.size(), _file);
    fclose(_file);
    _file = fopen(_path, strcmp(mode, "rb") == 0 ? "rb" : "r+b");
    REQUIRE(_file != nullptr);

    if (type == MEDIATYPE_WOZ)
      _media = std::make_unique<MediaTypeWOZ>();
    else
      _media = std::make_unique<MediaTypeDSK>();
    _media->_mediatype = type;
    _mounted = _media->mount(_file, image.size()) == MEDIATYPE_WOZ;
  }

  ~DiskIIImage()
  {
    _media->unmount();
    remove(_path);
  }

  bool mounted() const { return _mounted; }
  bool hasTrack(int quarterTrack) { return woz()->trackmap(quarterTrack) != 0xff; }
  uint8_t bitTiming() { return woz()->optimal_bit_timing; }

  Track track(int quarterTrack)
  {
    TRK_bitstream *stream = woz()->get_track(quarterTrack);
    return {Bytes(stream->data, stream->data + stream->len_bytes), stream->len_bits};
  }

  // Disk bytes as the bits the computer sends, each byte's top bit first
  error_is_true writeBytes(int quarterTrack, size_t startBit, const Bytes &written)
  {
    return _media->writeBits(quarterTrack, startBit, written.data(), written.size() * 8);
  }

  error_is_true writeSector(int quarterTrack, int sector, const Bytes &data);

  Bytes contents()
  {
    Bytes data;
    fflush(_file);
    fseek(_file, 0, SEEK_SET);
    for (int next = fgetc(_file); next != EOF; next = fgetc(_file))
      data.push_back(next);
    return data;
  }

private:
  MediaTypeWOZ *woz() { return static_cast<MediaTypeWOZ *>(_media.get()); }

  const char *_path = "disk_ii_media_test.tmp";
  FILE *_file;
  std::unique_ptr<MediaType> _media;
  bool _mounted = false;
};

Bytes numbered_sectors(size_t tracks)
{
  Bytes image(tracks * TRACK_SIZE);
  for (size_t idx = 0; idx < image.size(); idx++)
    image[idx] = (uint8_t)(idx / SECTOR_SIZE * 5 + idx);
  return image;
}

Bytes sector_of(const Bytes &image, size_t track, size_t sector)
{
  auto start = image.begin() + track * TRACK_SIZE + sector * SECTOR_SIZE;
  return Bytes(start, start + SECTOR_SIZE);
}

// The bytes the drive's read latch would see: bits shift in until the top one is set.
Bytes nibbles(const Track &track)
{
  Bytes result;
  uint8_t latch = 0;
  for (uint32_t bit = 0; bit < track.bits; bit++)
  {
    latch = (latch << 1) | ((track.data[bit / 8] >> (7 - bit % 8)) & 1);
    if (latch & 0x80)
    {
      result.push_back(latch);
      latch = 0;
    }
  }
  return result;
}

uint8_t four_and_four(const Bytes &stream, size_t position)
{
  return ((stream[position] << 1) | 1) & stream[position + 1];
}

struct Sector
{
  uint8_t volume, track, sector, checksum;
  Bytes data;
};

std::vector<Sector> sectors(const Track &track)
{
  Bytes stream = nibbles(track);
  std::vector<Sector> found;
  Sector current{};
  for (size_t idx = 0; idx + 3 <= stream.size(); idx++)
  {
    if (stream[idx] != 0xd5 || stream[idx + 1] != 0xaa)
      continue;
    if (stream[idx + 2] == 0x96 && idx + 11 <= stream.size())
    {
      current = {four_and_four(stream, idx + 3), four_and_four(stream, idx + 5),
                 four_and_four(stream, idx + 7), four_and_four(stream, idx + 9), {}};
    }
    else if (stream[idx + 2] == 0xad && idx + 3 + 343 <= stream.size())
    {
      uint8_t decoded[343];
      AppleGCRCodec::decodeDisk2Sector(decoded, &stream[idx + 3]);
      current.data.assign(decoded, decoded + SECTOR_SIZE);
      found.push_back(current);
    }
  }
  return found;
}

void put16(Bytes &image, size_t offset, uint16_t value)
{
  u16le_t stored;
  stored = value;
  memcpy(&image[offset], &stored, sizeof(stored));
}

void put32(Bytes &image, size_t offset, uint32_t value)
{
  u32le_t stored;
  stored = value;
  memcpy(&image[offset], &stored, sizeof(stored));
}

// Header, INFO, and a TMAP with track 0 at quarter tracks 0 and 1.
Bytes woz_image(char version, size_t length)
{
  Bytes image(length, 0);
  const uint8_t header[8] = {'W', 'O', 'Z', (uint8_t)version, 0xff, 0x0a, 0x0d, 0x0a};
  memcpy(image.data(), header, sizeof(header));
  memcpy(&image[12], "INFO", 4);
  memcpy(&image[80], "TMAP", 4);
  std::fill_n(image.begin() + 88, MAX_TRACKS, 0xff);
  image[88] = image[89] = 0;
  memcpy(&image[248], "TRKS", 4);
  return image;
}

Bytes woz1_image(uint16_t bytesUsed, uint16_t bitCount)
{
  Bytes image = woz_image('1', 256 + WOZ_TRACK_BYTES + 10);
  for (size_t idx = 0; idx < WOZ_TRACK_BYTES; idx++)
    image[256 + idx] = (uint8_t)(idx * 3 + 1);
  put16(image, 256 + WOZ_TRACK_BYTES, bytesUsed);
  put16(image, 256 + WOZ_TRACK_BYTES + 2, bitCount);
  return image;
}

// Where the computer starts writing a sector's data field: past its address field,
// in the gap before the data mark
size_t write_start(int sector)
{
  return 16 * 10 + sector * 3134 + 14 * 8 + 3 * 10;
}

// The disk bytes the computer writes for one sector: a few sync bytes, then the
// data field with its marks
Bytes data_field(int sector, const Bytes &data)
{
  Bytes trackSectors(TRACK_SIZE, 0);
  std::copy(data.begin(), data.end(), trackSectors.begin() + sector * SECTOR_SIZE);
  Track track{Bytes(WOZ_TRACK_BYTES, 0), 0};
  track.bits = AppleGCRCodec::encodeDisk2Track(track.data.data(), trackSectors.data(), 0);

  Bytes stream = nibbles(track);
  int seen = 0;
  for (size_t idx = 0; idx + 3 + 343 + 3 <= stream.size(); idx++)
    if (stream[idx] == 0xd5 && stream[idx + 1] == 0xaa && stream[idx + 2] == 0xad
        && seen++ == sector)
    {
      Bytes field(4, 0xff);
      field.insert(field.end(), stream.begin() + idx, stream.begin() + idx + 3 + 343 + 3);
      return field;
    }
  FAIL("no data field for sector " << sector);
  return {};
}

error_is_true DiskIIImage::writeSector(int quarterTrack, int sector, const Bytes &data)
{
  return writeBytes(quarterTrack, write_start(sector), data_field(sector, data));
}

} // namespace

TEST_CASE("a sector image's tracks hold its sectors in the order its type says")
{
  const struct { mediatype_t type; const int *order; } kinds[] = {
    {MEDIATYPE_DO, DOS_ORDER}, {MEDIATYPE_DSK, DOS_ORDER}, {MEDIATYPE_PO, PRODOS_ORDER},
  };
  Bytes image = numbered_sectors(35);

  for (const auto &kind : kinds)
  {
    CAPTURE(kind.type);
    DiskIIImage disk(image, kind.type);
    REQUIRE(disk.mounted());
    CHECK(disk.bitTiming() == 32);

    for (size_t track : {0, 17, 34})
    {
      CAPTURE(track);
      auto found = sectors(disk.track(track * 4));
      REQUIRE(found.size() == SECTORS_PER_TRACK);
      for (size_t number = 0; number < SECTORS_PER_TRACK; number++)
      {
        CAPTURE(number);
        CHECK(found[number].volume == 254);
        CHECK(found[number].track == track);
        CHECK(found[number].sector == number);
        CHECK(found[number].checksum == (254 ^ track ^ number));
        CHECK(found[number].data == sector_of(image, track, kind.order[number]));
      }
    }
  }
}

TEST_CASE("a sector image's tracks sit at their own quarter track and its neighbors")
{
  for (size_t tracks : {35, 36, 40})
  {
    CAPTURE(tracks);
    DiskIIImage disk(numbered_sectors(tracks), MEDIATYPE_DO);
    REQUIRE(disk.mounted());

    CHECK(disk.hasTrack(0));
    CHECK(disk.hasTrack(1));
    CHECK_FALSE(disk.hasTrack(2));
    for (int quarter : {3, 4, 5})
      CHECK(sectors(disk.track(quarter))[0].track == 1);
    CHECK(sectors(disk.track((tracks - 1) * 4))[0].track == tracks - 1);
    CHECK_FALSE(disk.hasTrack((tracks - 1) * 4 + 2));
    CHECK_FALSE(disk.hasTrack(MAX_TRACKS - 1));
  }
}

TEST_CASE("a sector image that isn't 35, 36, or 40 tracks is refused")
{
  DiskIIImage disk(numbered_sectors(34), MEDIATYPE_DO);
  CHECK_FALSE(disk.mounted());
}

TEST_CASE("a written sector lands in the image and in its track")
{
  const struct { mediatype_t type; const int *order; } kinds[] = {
    {MEDIATYPE_DO, DOS_ORDER}, {MEDIATYPE_DSK, DOS_ORDER}, {MEDIATYPE_PO, PRODOS_ORDER},
  };
  Bytes image = numbered_sectors(35);
  Bytes data(SECTOR_SIZE, 0x5a);
  data[7] = 0x13;

  for (const auto &kind : kinds)
  {
    CAPTURE(kind.type);
    for (int number : {0, 1, 6, 15})
    {
      CAPTURE(number);
      DiskIIImage disk(image, kind.type);
      REQUIRE(disk.writeSector(3 * 4, number, data).is_success());

      Bytes expected = image;
      std::copy(data.begin(), data.end(),
                expected.begin() + 3 * TRACK_SIZE + kind.order[number] * SECTOR_SIZE);
      CHECK(disk.contents() == expected);

      DiskIIImage fresh(expected, kind.type);
      CHECK(disk.track(3 * 4).data == fresh.track(3 * 4).data);
      CHECK(disk.track(3 * 4).bits == fresh.track(3 * 4).bits);
    }
  }
}

TEST_CASE("a write between tracks is refused and leaves the image alone")
{
  Bytes image = numbered_sectors(35);
  DiskIIImage disk(image, MEDIATYPE_DO);

  CHECK(disk.writeSector(2, 15, Bytes(SECTOR_SIZE, 0x5a)).is_error());
  CHECK(disk.contents() == image);
}

TEST_CASE("a write with no data mark is refused and leaves the image alone")
{
  Bytes image = numbered_sectors(35);
  DiskIIImage disk(image, MEDIATYPE_DO);
  Bytes written = data_field(4, Bytes(SECTOR_SIZE, 0x5a));
  written[4 + 2] = 0x96;

  CHECK(disk.writeBytes(3 * 4, write_start(4), written).is_error());
  CHECK(disk.contents() == image);
}

TEST_CASE("a data field cut short is refused and leaves the image alone")
{
  Bytes image = numbered_sectors(35);
  DiskIIImage disk(image, MEDIATYPE_DO);
  Bytes written = data_field(4, Bytes(SECTOR_SIZE, 0x5a));
  written.erase(written.begin() + 100);

  CHECK(disk.writeBytes(3 * 4, write_start(4), written).is_error());
  CHECK(disk.contents() == image);
}

TEST_CASE("a sector whose checksum doesn't match is still written")
{
  Bytes image = numbered_sectors(35);
  DiskIIImage disk(image, MEDIATYPE_DO);
  Bytes written = data_field(0, Bytes(SECTOR_SIZE, 0x5a));
  // the checksum is the last byte of the data field, before its epilogue
  size_t checksum = written.size() - 4;
  written[checksum] = written[checksum] == 0x96 ? 0x97 : 0x96;

  CHECK(disk.writeBytes(0, write_start(0), written).is_success());
  CHECK(disk.contents() != image);
}

TEST_CASE("a write to an image opened read-only fails")
{
  Bytes image = numbered_sectors(35);
  DiskIIImage disk(image, MEDIATYPE_DO, "rb");
  Track before = disk.track(0);

  CHECK(disk.writeSector(0, 0, Bytes(SECTOR_SIZE, 0x5a)).is_error());
  CHECK(disk.contents() == image);
  CHECK(disk.track(0).data == before.data);
}

TEST_CASE("a WOZ1 track is served as stored and can't be written")
{
  Bytes image = woz1_image(6400, 51000);
  DiskIIImage disk(image, MEDIATYPE_WOZ);
  REQUIRE(disk.mounted());

  CHECK(disk.bitTiming() == 32);
  CHECK(disk.hasTrack(1));
  CHECK_FALSE(disk.hasTrack(2));
  Track track = disk.track(0);
  CHECK(track.bits == 51000);
  CHECK(track.data == Bytes(image.begin() + 256, image.begin() + 256 + 6400));
  CHECK(disk.writeSector(0, 0, Bytes(SECTOR_SIZE, 0x5a)).is_error());
  CHECK(disk.contents() == image);
}

TEST_CASE("a WOZ1 track longer than its record is refused")
{
  DiskIIImage disk(woz1_image(WOZ_TRACK_BYTES + 1, 51000), MEDIATYPE_WOZ);
  CHECK_FALSE(disk.mounted());
}

TEST_CASE("a WOZ1 track map naming a track the image doesn't hold is refused")
{
  // The second record is past the end of the file.
  Bytes missing = woz1_image(6400, 51000);
  missing[88 + 4] = 1;
  DiskIIImage absent(missing, MEDIATYPE_WOZ);
  CHECK_FALSE(absent.mounted());

  // The second record is there, but records no bits.
  Bytes blank = woz1_image(6400, 51000);
  blank.resize(256 + 2 * 6656);
  blank[88 + 4] = 1;
  DiskIIImage empty(blank, MEDIATYPE_WOZ);
  CHECK_FALSE(empty.mounted());

  Bytes outside = woz1_image(6400, 51000);
  outside[88 + 4] = MAX_TRACKS;
  DiskIIImage nonexistent(outside, MEDIATYPE_WOZ);
  CHECK_FALSE(nonexistent.mounted());
}

TEST_CASE("a WOZ1 track with more bits than bytes is refused")
{
  DiskIIImage disk(woz1_image(6400, 6400 * 8 + 1), MEDIATYPE_WOZ);
  CHECK_FALSE(disk.mounted());
}

TEST_CASE("a WOZ1 track the map doesn't name is not read")
{
  // The second record is not a valid track, but nothing leads the head to it.
  Bytes image = woz1_image(6400, 51000);
  image.resize(256 + 2 * 6656, 0xff);
  DiskIIImage disk(image, MEDIATYPE_WOZ);
  REQUIRE(disk.mounted());
  CHECK(disk.track(0).bits == 51000);
}

TEST_CASE("a WOZ2 track is read from the blocks its entry names")
{
  constexpr size_t TRACK_BLOCKS = 13;
  Bytes image = woz_image('2', (3 + TRACK_BLOCKS) * 512);
  image[20 + 39] = 31; // optimal bit timing
  put16(image, 256, 3);
  put16(image, 258, TRACK_BLOCKS);
  put32(image, 260, 50304);
  for (size_t idx = 3 * 512; idx < image.size(); idx++)
    image[idx] = (uint8_t)(idx * 3 + 1);

  DiskIIImage disk(image, MEDIATYPE_WOZ);
  REQUIRE(disk.mounted());

  CHECK(disk.bitTiming() == 31);
  Track track = disk.track(0);
  CHECK(track.bits == 50304);
  CHECK(track.data == Bytes(image.begin() + 3 * 512, image.begin() + 3 * 512 + 50304 / 8));
}

TEST_CASE("a WOZ2 track longer than the drive's buffer is refused")
{
  constexpr size_t TRACK_BLOCKS = 19;
  Bytes image = woz_image('2', (3 + TRACK_BLOCKS) * 512);
  put16(image, 256, 3);
  put16(image, 258, TRACK_BLOCKS);
  put32(image, 260, WOZ_TRACK_BYTES * 8 + 1);

  DiskIIImage disk(image, MEDIATYPE_WOZ);
  CHECK_FALSE(disk.mounted());
}

TEST_CASE("a WOZ2 track map naming a track the image doesn't have is refused")
{
  for (uint8_t entry : {1, MAX_TRACKS})
  {
    CAPTURE(entry);
    Bytes image = woz_image('2', (3 + 13) * 512);
    image[88 + 4] = entry;
    put16(image, 256, 3);
    put16(image, 258, 13);
    put32(image, 260, 50304);

    DiskIIImage disk(image, MEDIATYPE_WOZ);
    CHECK_FALSE(disk.mounted());
  }
}

TEST_CASE("a file without a WOZ header is refused")
{
  DiskIIImage disk(numbered_sectors(1), MEDIATYPE_WOZ);
  CHECK_FALSE(disk.mounted());
}
