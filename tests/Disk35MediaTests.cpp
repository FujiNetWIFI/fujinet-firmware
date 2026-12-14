#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdio>
#include <cstring>
#include <vector>

#include "AppleGCRCodec.h"
#include "DiskCopy42Media.h"
#include "Disk35Xlate.h"
#include "MOOFMedia.h"
#include "MediaFormats.h"
#include "fujiHost.h"

// media.cpp's sibling-file helpers go through the host; these tests never reach them.
const char *fujiHost::get_prefix() { return ""; }
bool fujiHost::file_exists(const char *) { return false; }
fnFile *fujiHost::fnfile_open(const char *, char *, int, const char *) { return nullptr; }
file_size_t fujiHost::file_size(fnFile *) { return file_size_t(-1); }

namespace
{

using Codec = AppleGCRCodec;

enum class ImageType
{
  UNKNOWN,
  DC42,
  VOLUME,
  MOOF,
  BLOCKS,
};
using BlockFormats = MediaFormats<ImageType::UNKNOWN,
                                  MediaFormat<DiskCopy42Media, ImageType::DC42>,
                                  MediaFormat<HD20Media, ImageType::VOLUME>>;
using FloppyFormats = MediaFormats<ImageType::UNKNOWN, MediaFormat<MOOFMedia, ImageType::MOOF>,
                                   MediaFormat<Disk35Xlate<BlockFormats>, ImageType::BLOCKS>>;

// A name of its own so a parallel ctest run cannot collide with other tests.
#define DISK35_TEST_FILE "disk35media_test.tmp"

constexpr uint32_t BLOCKS_PER_SIDE = 800;
constexpr size_t DC42_HEADER_SIZE = 0x54;

using Bytes = std::vector<uint8_t>;

void put16be(Bytes &image, size_t offset, uint16_t value)
{
  image[offset] = value >> 8;
  image[offset + 1] = value;
}

void put32be(Bytes &image, size_t offset, uint32_t value)
{
  put16be(image, offset, value >> 16);
  put16be(image, offset + 2, value);
}

void put16le(Bytes &image, size_t offset, uint16_t value)
{
  image[offset] = value;
  image[offset + 1] = value >> 8;
}

void put32le(Bytes &image, size_t offset, uint32_t value)
{
  put16le(image, offset, value);
  put16le(image, offset + 2, value >> 16);
}

// Every block starts with its own number, so a block read from the wrong place shows.
Bytes numbered_blocks(uint32_t count)
{
  Bytes image(count * MAC_BLOCK_SIZE);
  for (size_t idx = 0; idx < image.size(); idx++)
    image[idx] = static_cast<uint8_t>(idx / MAC_BLOCK_SIZE * 7 + idx);
  return image;
}

Bytes numbered_tags(uint32_t count)
{
  Bytes tags(count * MAC_TAG_SIZE);
  for (size_t idx = 0; idx < tags.size(); idx++)
    tags[idx] = static_cast<uint8_t>(idx * 3 + 1);
  return tags;
}

Bytes dc42_image(const Bytes &data, const Bytes &tags)
{
  Bytes image(DC42_HEADER_SIZE, 0);
  put32be(image, 0x40, data.size());
  put32be(image, 0x44, tags.size());
  put16be(image, 0x52, 0x0100);
  image.insert(image.end(), data.begin(), data.end());
  image.insert(image.end(), tags.begin(), tags.end());
  return image;
}

void image_file(const Bytes &image)
{
  FILE *file = std::fopen(DISK35_TEST_FILE, "w+b");
  REQUIRE(file != nullptr);
  REQUIRE(std::fwrite(image.data(), 1, image.size(), file) == image.size());
  std::fclose(file);
}

// Read through a handle of its own, so it only sees what was flushed.
Bytes file_contents()
{
  FILE *file = std::fopen(DISK35_TEST_FILE, "rb");
  REQUIRE(file != nullptr);
  std::fseek(file, 0, SEEK_END);
  Bytes contents(std::ftell(file));
  std::fseek(file, 0, SEEK_SET);
  REQUIRE(std::fread(contents.data(), 1, contents.size(), file) == contents.size());
  std::fclose(file);
  return contents;
}

void remove_image()
{
  std::remove(DISK35_TEST_FILE);
}

std::unique_ptr<FluxMedia> open_floppy(const char *name, bool readOnly = false)
{
  FILE *file = std::fopen(DISK35_TEST_FILE, "r+b");
  REQUIRE(file != nullptr);
  auto media = FloppyFormats::open<FluxMedia>(name, file, nullptr, readOnly, 0);
  if (media == nullptr)
    std::fclose(file);
  return media;
}

uint32_t first_block(int cylinder, int side, int sides)
{
  return Codec::disk35SectorsBefore(cylinder) * sides
         + side * Codec::disk35SectorsPerTrack(cylinder);
}

// The track a 3.5" drive reads for one cylinder and side of an image of data and tags.
Bytes encoded_track(const Bytes &data, const Bytes &tags, int cylinder, int side, int sides)
{
  int count = Codec::disk35SectorsPerTrack(cylinder);
  uint32_t first = first_block(cylinder, side, sides);
  Bytes sectors(data.begin() + first * MAC_BLOCK_SIZE,
                data.begin() + (first + count) * MAC_BLOCK_SIZE);
  Bytes sectorTags(count * MAC_TAG_SIZE, 0);
  if (!tags.empty())
    sectorTags.assign(tags.begin() + first * MAC_TAG_SIZE,
                      tags.begin() + (first + count) * MAC_TAG_SIZE);
  Bytes bits(Codec::disk35TrackBytes(cylinder));
  uint8_t format =
      sides == 2 ? Codec::DISK35_FORMAT_DOUBLE_SIDED : Codec::DISK35_FORMAT_SINGLE_SIDED;
  REQUIRE(Codec::encodeDisk35Track(sectors.data(), sectorTags.data(), cylinder, side, format,
                                   bits.data(), bits.size())
          != 0);
  return bits;
}

Bytes bits_of(const FluxTrack *track)
{
  REQUIRE(track != nullptr);
  return Bytes(track->bits, track->bits + track->byteCount);
}

// A MOOF of one side 0 track at cylinder 0, its bits in block 3.
Bytes moof_image(uint8_t diskType, uint32_t bitCount)
{
  uint32_t byteCount = (bitCount + 7) / 8;
  Bytes image(3 * 512 + byteCount, 0);
  std::memcpy(&image[0], "MOOF\xff\x0a\x0d\x0a", 8);
  std::memcpy(&image[12], "INFO", 4);
  image[20] = 1;
  image[21] = diskType;
  image[24] = 16;
  std::memcpy(&image[80], "TMAP", 4);
  std::memset(&image[88], 0xff, FLUX_MAX_TRACKS);
  image[88] = 0;
  std::memcpy(&image[248], "TRKS", 4);
  put16le(image, 256, 3);
  put16le(image, 258, (byteCount + 511) / 512);
  put32le(image, 260, bitCount);
  for (uint32_t idx = 0; idx < byteCount; idx++)
    image[3 * 512 + idx] = static_cast<uint8_t>(idx * 5 + 2);
  return image;
}

} // namespace

TEST_CASE("an 800K image is two sides of 80 cylinders, its blocks in Mac order")
{
  Bytes data = numbered_blocks(2 * BLOCKS_PER_SIDE);
  image_file(data);
  auto disk = open_floppy("system.dsk");
  REQUIRE(disk != nullptr);
  CHECK(disk->sideCount() == 2);
  CHECK(disk->cylinderCount() == Codec::DISK35_CYLINDERS);
  CHECK(disk->bitTiming() == Codec::DISK35_BIT_TIMING);
  CHECK(!disk->isReadOnly());
  for (int cylinder : {0, 17, 79})
    for (int side : {0, 1})
    {
      CAPTURE(cylinder);
      CAPTURE(side);
      CHECK(disk->track(cylinder, side)->bitCount == Codec::disk35TrackBits(cylinder));
      CHECK(bits_of(disk->track(cylinder, side))
            == encoded_track(data, {}, cylinder, side, 2));
    }
  disk.reset();
  remove_image();
}

TEST_CASE("a 400K image has one side")
{
  Bytes data = numbered_blocks(BLOCKS_PER_SIDE);
  image_file(data);
  auto disk = open_floppy("system.img");
  REQUIRE(disk != nullptr);
  CHECK(disk->sideCount() == 1);
  CHECK(bits_of(disk->track(40, 0)) == encoded_track(data, {}, 40, 0, 1));
  CHECK(disk->track(40, 1) == nullptr);
  disk.reset();
  remove_image();
}

TEST_CASE("a DiskCopy 4.2 image's tags go into its sectors")
{
  Bytes data = numbered_blocks(BLOCKS_PER_SIDE);
  Bytes tags = numbered_tags(BLOCKS_PER_SIDE);
  image_file(dc42_image(data, tags));
  auto disk = open_floppy("system.image");
  REQUIRE(disk != nullptr);
  CHECK(bits_of(disk->track(5, 0)) == encoded_track(data, tags, 5, 0, 1));
  disk.reset();
  remove_image();
}

TEST_CASE("a DiskCopy 4.2 image without tags reads zeroed ones")
{
  Bytes data = numbered_blocks(BLOCKS_PER_SIDE);
  image_file(dc42_image(data, {}));
  auto disk = open_floppy("system.image");
  REQUIRE(disk != nullptr);
  CHECK(bits_of(disk->track(5, 0)) == encoded_track(data, {}, 5, 0, 1));
  disk.reset();
  remove_image();
}

TEST_CASE("an image that isn't 400K or 800K is refused")
{
  image_file(numbered_blocks(BLOCKS_PER_SIDE + 1));
  CHECK(open_floppy("system.dsk") == nullptr);
  remove_image();
}

TEST_CASE("a written track's sectors land in the file, tags included, and in the track")
{
  Bytes data = numbered_blocks(BLOCKS_PER_SIDE);
  Bytes tags = numbered_tags(BLOCKS_PER_SIDE);
  image_file(dc42_image(data, tags));

  const int cylinder = 20, sector = 3;
  uint32_t block = first_block(cylinder, 0, 1) + sector;
  Bytes expectedData = data;
  Bytes expectedTags = tags;
  std::fill_n(expectedData.begin() + block * MAC_BLOCK_SIZE, MAC_BLOCK_SIZE, 0x5a);
  std::fill_n(expectedTags.begin() + block * MAC_TAG_SIZE, MAC_TAG_SIZE, 0xc3);
  Bytes written = encoded_track(expectedData, expectedTags, cylinder, 0, 1);

  auto disk = open_floppy("system.image");
  REQUIRE(disk != nullptr);
  REQUIRE(disk->writeBits(cylinder, 0, 0, written.data(), Codec::disk35TrackBits(cylinder))
              .is_success());
  CHECK(bits_of(disk->track(cylinder, 0)) == written);
  REQUIRE(disk->close().is_success());
  CHECK(file_contents() == dc42_image(expectedData, expectedTags));
  disk.reset();
  remove_image();
}

TEST_CASE("a write is refused on a read-only disk or with no sector in it")
{
  Bytes data = numbered_blocks(BLOCKS_PER_SIDE);
  image_file(data);
  Bytes written = encoded_track(data, {}, 0, 0, 1);

  SUBCASE("read-only")
  {
    auto disk = open_floppy("system.dsk", true);
    REQUIRE(disk != nullptr);
    CHECK(disk->isReadOnly());
    CHECK(disk->writeBits(0, 0, 0, written.data(), Codec::disk35TrackBits(0)).is_error());
  }
  SUBCASE("no sector")
  {
    auto disk = open_floppy("system.dsk");
    REQUIRE(disk != nullptr);
    Bytes blank(written.size(), 0xff);
    CHECK(disk->writeBits(0, 0, 0, blank.data(), blank.size() * 8).is_error());
  }
  CHECK(file_contents() == data);
  remove_image();
}

TEST_CASE("a MOOF serves the tracks its map names and can't be written")
{
  Bytes image = moof_image(2, 60000);
  image_file(image);
  auto disk = open_floppy("system.moof");
  REQUIRE(disk != nullptr);
  CHECK(disk->isReadOnly());
  CHECK(disk->sideCount() == 2);
  CHECK(disk->cylinderCount() == 1);
  CHECK(disk->bitTiming() == 16);
  CHECK(disk->track(0, 0)->bitCount == 60000);
  CHECK(bits_of(disk->track(0, 0)) == Bytes(image.begin() + 3 * 512, image.end()));
  CHECK(disk->track(0, 1) == nullptr);
  CHECK(disk->track(1, 0) == nullptr);
  CHECK(disk->writeBits(0, 0, 0, image.data(), 8).is_error());
  disk.reset();
  remove_image();
}

TEST_CASE("an MFM MOOF is refused")
{
  image_file(moof_image(3, 60000));
  CHECK(open_floppy("system.moof") == nullptr);
  remove_image();
}
