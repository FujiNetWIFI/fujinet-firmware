#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "Apple2MG.h"
#include "AppleGCRCodec.h"
#include "MediaFormats.h"
#include "WOZImage.h"
#include "GCRXlate.h"
#include "fujiHost.h"

// Neither format opens anything through the host; these satisfy media.cpp and Apple2MG.
void fujiHost::set_type(fujiHostType type) { _type = type; }
const char *fujiHost::get_prefix() { return ""; }
bool fujiHost::file_exists(const char *) { return false; }
fnFile *fujiHost::fnfile_open(const char *, char *, int, const char *) { return nullptr; }
file_size_t fujiHost::file_size(fnFile *) { return file_size_t(-1); }

namespace
{

enum class TestType
{
    Unknown,
    Blocks,
};
using BlockFormats = MediaFormats<TestType::Unknown, MediaFormat<Apple2MG, TestType::Blocks>>;
using Translator = GCRXlate<BlockFormats>;

// A name of its own so a parallel ctest run cannot collide with other tests.
#define FLUX_TEST_FILE "fluxmedia_test.tmp"

constexpr size_t SECTOR_SIZE = 256;
constexpr size_t TRACK_SIZE = 16 * SECTOR_SIZE;
constexpr size_t TWOMG_HEADER_SIZE = 64;

// The image sector behind each sector number on the disk.
const int DOS_ORDER[16] = {0, 7, 14, 6, 13, 5, 12, 4, 11, 3, 10, 2, 9, 1, 8, 15};
const int PRODOS_ORDER[16] = {0, 8, 1, 9, 2, 10, 3, 11, 4, 12, 5, 13, 6, 14, 7, 15};

using Bytes = std::vector<uint8_t>;

Bytes numbered_sectors(size_t tracks)
{
    Bytes image(tracks * TRACK_SIZE);
    for (size_t idx = 0; idx < image.size(); idx++)
        image[idx] = static_cast<uint8_t>(idx / SECTOR_SIZE * 5 + idx);
    return image;
}

void image_file(const Bytes &image)
{
    FILE *file = std::fopen(FLUX_TEST_FILE, "w+b");
    REQUIRE(file != nullptr);
    REQUIRE(std::fwrite(image.data(), 1, image.size(), file) == image.size());
    std::fclose(file);
}

// A 2MG header for numBlocks blocks, then data.
void twomg_file(uint32_t numBlocks, const Bytes &data)
{
    FILE *file = std::fopen(FLUX_TEST_FILE, "w+b");
    REQUIRE(file != nullptr);
    REQUIRE(Apple2MG::write2MGHeader(file, numBlocks).is_success());
    REQUIRE(std::fwrite(data.data(), 1, data.size(), file) == data.size());
    std::fclose(file);
}

// Read through a handle of its own, so it only sees what was flushed.
Bytes file_contents()
{
    FILE *file = std::fopen(FLUX_TEST_FILE, "rb");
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
    std::remove(FLUX_TEST_FILE);
}

// The media owns its handle; a refused one is still the caller's, so it is read
// to show it wasn't closed, then closed here.
template <typename T>
std::unique_ptr<T> open_image(const char *name, bool readOnly = false)
{
    FILE *file = std::fopen(FLUX_TEST_FILE, "r+b");
    REQUIRE(file != nullptr);
    auto media = Media::open<T>(name, file, nullptr, readOnly);
    if (media == nullptr)
    {
        uint8_t first;
        CHECK(std::fseek(file, 0, SEEK_SET) == 0);
        CHECK(std::fread(&first, 1, 1, file) == 1);
        std::fclose(file);
    }
    return media;
}

Bytes bits_of(const FluxTrack *track)
{
    REQUIRE(track != nullptr);
    return Bytes(track->bits, track->bits + track->byteCount);
}

// The bits of a track of image whose sectors are kept in order.
Bytes encoded(const Bytes &image, uint8_t track, const int *order)
{
    Bytes sectors(TRACK_SIZE);
    for (int sector = 0; sector < 16; sector++)
        memcpy(&sectors[sector * SECTOR_SIZE],
               &image[track * TRACK_SIZE + order[sector] * SECTOR_SIZE], SECTOR_SIZE);
    Bytes bits(AppleGCRCodec::DISK2_TRACK_BYTES, 0);
    AppleGCRCodec::encodeDisk2Track(bits.data(), sectors.data(), track);
    return bits;
}

// The bytes the drive's read latch would see: bits shift in until the top one is set.
Bytes nibbles(const Bytes &bits, uint32_t bitCount)
{
    Bytes result;
    uint8_t latch = 0;
    for (uint32_t bit = 0; bit < bitCount; bit++)
    {
        latch = (latch << 1) | ((bits[bit / 8] >> (7 - bit % 8)) & 1);
        if (latch & 0x80)
        {
            result.push_back(latch);
            latch = 0;
        }
    }
    return result;
}

// Where the computer starts writing sector's data field, in bits from the start of
// the track: past the lead sync, the sectors before it, its address field, and a
// few sync bytes.
size_t write_start(int sector)
{
    return 16 * 10 + sector * 3134 + 14 * 8 + 3 * 10;
}

// The disk bytes the computer writes for one sector: a few sync bytes, then the
// data field with its marks.
Bytes data_field(int sector, const Bytes &data)
{
    Bytes sectors(TRACK_SIZE, 0);
    std::copy(data.begin(), data.end(), sectors.begin() + sector * SECTOR_SIZE);
    Bytes bits(AppleGCRCodec::DISK2_TRACK_BYTES, 0);
    uint32_t bitCount = AppleGCRCodec::encodeDisk2Track(bits.data(), sectors.data(), 0);

    Bytes stream = nibbles(bits, bitCount);
    int seen = 0;
    for (size_t idx = 0; idx + 3 + 343 + 3 <= stream.size(); idx++)
        if (stream[idx] == 0xd5 && stream[idx + 1] == 0xaa && stream[idx + 2] == 0xad
            && seen++ == sector)
        {
            Bytes field(4 + 3 + 343 + 3, 0xff);
            std::copy(stream.begin() + idx, stream.begin() + idx + 3 + 343 + 3,
                      field.begin() + 4);
            return field;
        }
    FAIL("no data field for sector " << sector);
    return {};
}

// Disk bytes as the bits the computer sends, each byte's top bit first.
error_is_true write_bytes(FluxMedia &disk, uint8_t trackNumber, size_t startBit,
                          const Bytes &written)
{
    return disk.writeBits(trackNumber, 0, startBit, written.data(), written.size() * 8);
}

error_is_true write_sector(FluxMedia &disk, uint8_t trackNumber, int sector,
                           const Bytes &data)
{
    return write_bytes(disk, trackNumber, write_start(sector), data_field(sector, data));
}

// Header and a TMAP with the first track at track numbers 0 and 1.
Bytes woz_image(char version, size_t length)
{
    Bytes image(length, 0);
    const uint8_t header[8] = {'W', 'O', 'Z', static_cast<uint8_t>(version), 0xff, 0x0a, 0x0d,
                               0x0a};
    memcpy(image.data(), header, sizeof(header));
    memset(&image[88], 0xff, FLUX_MAX_TRACKS);
    image[88] = image[89] = 0;
    return image;
}

void put16(Bytes &image, size_t offset, uint16_t value)
{
    image[offset] = value & 0xff;
    image[offset + 1] = value >> 8;
}

// WOZ2: one track of bitCount bits in the blocks from block 3.
Bytes woz2_image(uint16_t bitCount)
{
    Bytes image = woz_image('2', (3 + 13) * 512);
    image[59] = 31;
    put16(image, 256, 3);
    put16(image, 258, 13);
    put16(image, 260, bitCount);
    for (size_t idx = 3 * 512; idx < image.size(); idx++)
        image[idx] = static_cast<uint8_t>(idx * 3 + 1);
    return image;
}

} // namespace

TEST_CASE("a sector image with no file system is encoded in the order its name gives")
{
    Bytes image = numbered_sectors(35);
    const struct { const char *name; const int *order; } kinds[] = {
        {"game.do", DOS_ORDER}, {"game.dsk", DOS_ORDER}, {"game.po", PRODOS_ORDER},
    };

    for (const auto &kind : kinds)
    {
        CAPTURE(kind.name);
        image_file(image);
        auto disk = open_image<Translator>(kind.name);
        REQUIRE(disk != nullptr);
        CHECK(disk->bitTiming() == 32);
        CHECK(disk->sideCount() == 1);
        CHECK(disk->cylinderCount() == 35);
        CHECK(bits_of(disk->track(0, 0)) == encoded(image, 0, kind.order));
        CHECK(bits_of(disk->track(34 * 4, 0)) == encoded(image, 34, kind.order));
        disk.reset();
        remove_image();
    }
}

TEST_CASE("track numbers sharing a track share its pointer, and the rest are blank")
{
    image_file(numbered_sectors(35));
    auto disk = open_image<Translator>("game.do");
    REQUIRE(disk != nullptr);
    CHECK(disk->track(0, 0) == disk->track(1, 0));
    CHECK(disk->track(2, 0) == nullptr);
    CHECK(disk->track(3, 0) == disk->track(4, 0));
    CHECK(disk->track(4, 0) == disk->track(5, 0));
    CHECK(disk->track(34 * 4 + 2, 0) == nullptr);
    CHECK(disk->track(FLUX_MAX_TRACKS, 0) == nullptr);
    CHECK(disk->sideCount() == 1);
    CHECK(disk->track(0, 1) == nullptr);
    disk.reset();
    remove_image();
}

TEST_CASE("36 and 40 track images are read, and 34 isn't")
{
    for (size_t tracks : {36, 40})
    {
        CAPTURE(tracks);
        image_file(numbered_sectors(tracks));
        auto disk = open_image<Translator>("game.po");
        REQUIRE(disk != nullptr);
        CHECK(disk->cylinderCount() == tracks);
        disk.reset();
        remove_image();
    }

    image_file(numbered_sectors(34));
    CHECK(open_image<Translator>("game.do") == nullptr);
    remove_image();
}

TEST_CASE("a 140K 2MG is read in ProDOS order, and an 800K one is refused")
{
    Bytes image = numbered_sectors(35);
    twomg_file(280, image);
    auto disk = open_image<Translator>("game.2mg");
    REQUIRE(disk != nullptr);
    CHECK(bits_of(disk->track(17 * 4, 0)) == encoded(image, 17, PRODOS_ORDER));
    disk.reset();
    remove_image();

    twomg_file(1600, Bytes(1600 * 512, 0));
    CHECK(open_image<Translator>("game.2mg") == nullptr);
    remove_image();
}

TEST_CASE("a file no block format accepts is refused")
{
    image_file(numbered_sectors(35));
    for (const char *name : {"game.woz", "game"})
    {
        CAPTURE(name);
        CHECK(open_image<Translator>(name) == nullptr);
    }
    remove_image();
}

TEST_CASE("a written sector lands in the file and its track")
{
    Bytes image = numbered_sectors(35);
    Bytes data(SECTOR_SIZE, 0x5a);
    // Sector number 1 is DOS sector 7.
    Bytes expected = image;
    std::fill_n(expected.begin() + 3 * TRACK_SIZE + 7 * SECTOR_SIZE, SECTOR_SIZE, 0x5a);

    image_file(image);
    auto disk = open_image<Translator>("game.do");
    REQUIRE(disk != nullptr);
    REQUIRE(write_sector(*disk, 3 * 4, 1, data).is_success());
    CHECK(bits_of(disk->track(3 * 4, 0)) == encoded(expected, 3, DOS_ORDER));
    REQUIRE(disk->close().is_success());
    CHECK(file_contents() == expected);
    disk.reset();
    remove_image();
}

TEST_CASE("a write is refused on a read-only disk, a blank track, or before a sector")
{
    image_file(numbered_sectors(35));
    Bytes data(SECTOR_SIZE, 0x5a);

    SUBCASE("read-only")
    {
        auto disk = open_image<Translator>("game.do", true);
        REQUIRE(disk != nullptr);
        CHECK(disk->isReadOnly());
        CHECK(write_sector(*disk, 0, 0, data).is_error());
    }
    SUBCASE("blank track")
    {
        auto disk = open_image<Translator>("game.do");
        REQUIRE(disk != nullptr);
        CHECK(write_sector(*disk, 2, 0, data).is_error());
    }
    SUBCASE("before the first sector")
    {
        auto disk = open_image<Translator>("game.do");
        REQUIRE(disk != nullptr);
        Bytes written = data_field(0, data);
        CHECK(write_bytes(*disk, 0, 100, written).is_error());
    }
    CHECK(file_contents() == numbered_sectors(35));
    remove_image();
}

TEST_CASE("a WOZ2 image serves the tracks its map names and can't be written")
{
    Bytes image = woz2_image(50304);
    image_file(image);
    auto disk = open_image<WOZImage>("game.woz");
    REQUIRE(disk != nullptr);
    CHECK(disk->isReadOnly());
    CHECK(disk->bitTiming() == 31);
    CHECK(disk->cylinderCount() == 1);
    CHECK(disk->track(0, 0)->bitCount == 50304);
    CHECK(bits_of(disk->track(0, 0))
          == Bytes(image.begin() + 3 * 512, image.begin() + 3 * 512 + 50304 / 8));
    CHECK(disk->track(0, 0) == disk->track(1, 0));
    CHECK(disk->track(2, 0) == nullptr);
    CHECK(write_sector(*disk, 0, 0, Bytes(SECTOR_SIZE, 0)).is_error());
    remove_image();
}

TEST_CASE("a WOZ image naming a track it doesn't hold is refused")
{
    Bytes missing = woz2_image(50304);
    missing[88 + 4] = 1;
    Bytes outside = woz2_image(50304);
    outside[88 + 4] = FLUX_MAX_TRACKS;
    Bytes truncated = woz2_image(50304);
    truncated.resize(4 * 512);

    for (const Bytes &image : {missing, outside, truncated, Bytes(TRACK_SIZE, 0)})
    {
        image_file(image);
        CHECK(open_image<WOZImage>("game.woz") == nullptr);
        remove_image();
    }
}

TEST_CASE("a WOZ1 track longer than the drive's buffer is refused")
{
    Bytes image = woz_image('1', 256 + 6656);
    put16(image, 256 + 6646, 6400);
    put16(image, 256 + 6648, 51000);
    image_file(image);
    auto disk = open_image<WOZImage>("game.woz");
    REQUIRE(disk != nullptr);
    CHECK(disk->track(0, 0)->byteCount == 6400);
    CHECK(disk->track(0, 0)->bitCount == 51000);
    remove_image();

    put16(image, 256 + 6646, 6647);
    image_file(image);
    CHECK(open_image<WOZImage>("game.woz") == nullptr);
    remove_image();
}

TEST_CASE("a WOZ1 track with no bits, or more bits than bytes, is refused")
{
    for (uint16_t bitCount : {0, 6400 * 8 + 1})
    {
        CAPTURE(bitCount);
        Bytes image = woz_image('1', 256 + 6656);
        put16(image, 256 + 6646, 6400);
        put16(image, 256 + 6648, bitCount);
        image_file(image);
        CHECK(open_image<WOZImage>("game.woz") == nullptr);
        remove_image();
    }
}

TEST_CASE("Disk II's own formats and SmartPort's together type every directory entry")
{
    using SmartPort = MediaFormats<0, MediaFormat<Apple2MG, 3>>;
    using Flux = MediaFormats<0, MediaFormat<WOZImage, 4>>;
    using Entries = JoinedMediaFormats<SmartPort, Flux>;

    CHECK(Entries::entryType("game.woz") == 4);
    for (const char *name : {"game.dsk", "game.do", "game.po", "game.hdv", "GAME.2MG"})
    {
        CAPTURE(name);
        CHECK(Entries::entryType(name) == 3);
    }
    CHECK(Entries::entryType("notes") == 0);
}
