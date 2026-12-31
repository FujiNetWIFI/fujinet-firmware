#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "DiskCopy42Media.h"
#include "MacDriveMedia.h"
#include "MediaFormats.h"
#include "fujiHost.h"

// media.cpp's sibling-file helpers go through the host; these tests never reach them.
const char *fujiHost::get_prefix() { return ""; }
bool fujiHost::file_exists(const char *) { return false; }
fnFile *fujiHost::fnfile_open(const char *, char *, int, const char *) { return nullptr; }
file_size_t fujiHost::file_size(fnFile *) { return file_size_t(-1); }

namespace
{

// fnFile is std::FILE here. A name of its own so a parallel ctest run cannot
// collide with the other format tests.
#define MAC_TEST_FILE "macdiskimage_test.dsk"

constexpr uint32_t VOLUME_BLOCKS = 64;
constexpr uint32_t ALLOCATION_START = 4;
constexpr uint32_t CATALOG_START = 10; // allocation blocks
constexpr uint32_t CATALOG_BLOCK = ALLOCATION_START + CATALOG_START;
constexpr uint32_t SYSTEM_FOLDER_ID = 0x1234;
constexpr size_t DC42_HEADER_SIZE = 0x54;

void put16(std::vector<uint8_t> &image, size_t offset, uint16_t value)
{
    u16be_t field;
    field = value;
    std::memcpy(&image[offset], &field, sizeof(field));
}

void put32(std::vector<uint8_t> &image, size_t offset, uint32_t value)
{
    u32be_t field;
    field = value;
    std::memcpy(&image[offset], &field, sizeof(field));
}

uint32_t get32(const std::vector<uint8_t> &image, size_t offset)
{
    u32be_t field;
    std::memcpy(&field, &image[offset], sizeof(field));
    return field;
}

// Every block starts with its own number, so a read from the wrong place shows.
std::vector<uint8_t> numbered_blocks(uint32_t count)
{
    std::vector<uint8_t> blocks(count * MAC_BLOCK_SIZE, 0);
    for (uint32_t block = 0; block < count; block++)
        put32(blocks, block * MAC_BLOCK_SIZE, block);
    return blocks;
}

// An HFS volume header in block 2 for a volume of VOLUME_BLOCKS, named "Fuji".
void put_hfs_header(std::vector<uint8_t> &volume, uint16_t allocationBlocks,
                    uint32_t blessedFolder)
{
    size_t mdb = 2 * MAC_BLOCK_SIZE;
    put16(volume, mdb + 0, 0x4244);
    put16(volume, mdb + 18, allocationBlocks);
    put32(volume, mdb + 20, MAC_BLOCK_SIZE);
    put16(volume, mdb + 28, ALLOCATION_START);
    volume[mdb + 36] = 4;
    std::memcpy(&volume[mdb + 37], "Fuji", 4);
    put32(volume, mdb + 92, blessedFolder);
    put16(volume, mdb + 150, CATALOG_START);
    put16(volume, mdb + 152, 2);
}

// A catalog leaf record for the root's "System Folder", after the node descriptor.
void put_system_folder(std::vector<uint8_t> &volume)
{
    size_t key = CATALOG_BLOCK * MAC_BLOCK_SIZE + 14;
    volume[key] = 19; // reserved byte, parent ID, name length, name
    put32(volume, key + 2, 2);
    volume[key + 6] = 13;
    std::memcpy(&volume[key + 7], "System Folder", 13);
    size_t record = key + 20;
    volume[record] = 1;
    put32(volume, record + 6, SYSTEM_FOLDER_ID);
}

std::vector<uint8_t> hfs_volume(uint16_t allocationBlocks, uint32_t blessedFolder)
{
    std::vector<uint8_t> volume = numbered_blocks(VOLUME_BLOCKS);
    put_hfs_header(volume, allocationBlocks, blessedFolder);
    put_system_folder(volume);
    // The alternate header, two blocks from the end.
    std::memcpy(&volume[(VOLUME_BLOCKS - 2) * MAC_BLOCK_SIZE], &volume[2 * MAC_BLOCK_SIZE],
                MAC_BLOCK_SIZE);
    return volume;
}

std::vector<uint8_t> dc42_image(const std::vector<uint8_t> &data)
{
    std::vector<uint8_t> image(DC42_HEADER_SIZE, 0);
    put32(image, 0x40, data.size());
    put16(image, 0x52, 0x0100);
    image.insert(image.end(), data.begin(), data.end());
    return image;
}

// A driver descriptor, a two-entry partition map, and an HFS partition of
// partitionBlocks at block 8.
std::vector<uint8_t> drive_image(const std::vector<uint8_t> &partition,
                                 uint32_t partitionBlocks,
                                 const char *partitionType = "Apple_HFS")
{
    std::vector<uint8_t> image(8 * MAC_BLOCK_SIZE, 0);
    put16(image, 0, 0x4552);
    put16(image, 2, MAC_BLOCK_SIZE);

    size_t driver = 1 * MAC_BLOCK_SIZE;
    put16(image, driver, 0x504D);
    put32(image, driver + 4, 2);
    put32(image, driver + 8, 4);
    put32(image, driver + 12, 4);
    std::strcpy(reinterpret_cast<char *>(&image[driver + 48]), "Apple_Driver43");

    size_t hfs = 2 * MAC_BLOCK_SIZE;
    put16(image, hfs, 0x504D);
    put32(image, hfs + 4, 2);
    put32(image, hfs + 8, 8);
    put32(image, hfs + 12, partitionBlocks);
    std::strcpy(reinterpret_cast<char *>(&image[hfs + 48]), partitionType);

    image.insert(image.end(), partition.begin(), partition.end());
    return image;
}

void write_file(const std::vector<uint8_t> &contents, const char *path = MAC_TEST_FILE)
{
    FILE *file = std::fopen(path, "wb");
    REQUIRE(file != nullptr);
    REQUIRE(std::fwrite(contents.data(), 1, contents.size(), file) == contents.size());
    std::fclose(file);
}

std::vector<uint8_t> read_file()
{
    FILE *file = std::fopen(MAC_TEST_FILE, "rb");
    REQUIRE(file != nullptr);
    std::fseek(file, 0, SEEK_END);
    std::vector<uint8_t> contents(std::ftell(file));
    std::fseek(file, 0, SEEK_SET);
    REQUIRE(std::fread(contents.data(), 1, contents.size(), file) == contents.size());
    std::fclose(file);
    return contents;
}

// The order an HD20 tries them in; the IDs only matter to directory listings.
enum class ImageType { UNKNOWN, DC42, DRIVE, VOLUME };
using HD20Formats = MediaFormats<ImageType::UNKNOWN,
                                 MediaFormat<DiskCopy42Media, ImageType::DC42>,
                                 MediaFormat<MacDriveMedia, ImageType::DRIVE>,
                                 MediaFormat<HD20Media, ImageType::VOLUME>>;

std::unique_ptr<HD20Media> open_image(bool readOnly, const char *path = MAC_TEST_FILE)
{
    FILE *file = std::fopen(path, "r+b");
    REQUIRE(file != nullptr);
    auto image = HD20Formats::open<HD20Media>(path, file, nullptr, readOnly, 0);
    if (image == nullptr)
        std::fclose(file);
    return image;
}

uint32_t number_of(HD20Media &image, uint32_t block)
{
    ByteBuffer buffer;
    REQUIRE(image.readBlock(block, buffer).is_success());
    REQUIRE(buffer.size() == MAC_BLOCK_SIZE);
    return get32(buffer, 0);
}

} // namespace

TEST_CASE("a Mac image opens only under a disk image name")
{
    write_file(numbered_blocks(VOLUME_BLOCKS), "macdiskimage_test.moof");
    CHECK(open_image(true, "macdiskimage_test.moof") == nullptr);
    std::remove("macdiskimage_test.moof");
}

TEST_CASE("a directory entry is a DiskCopy 4.2 image only under a DiskCopy name")
{
    CHECK(HD20Formats::entryType("System.image") == ImageType::DC42);
    CHECK(HD20Formats::entryType("System.DC42") == ImageType::DC42);
    CHECK(HD20Formats::entryType("System.dsk") == ImageType::DRIVE);
    CHECK(HD20Formats::entryType("System7.5.img") == ImageType::DRIVE);
    CHECK(HD20Formats::entryType("System.txt") == ImageType::UNKNOWN);
}

TEST_CASE("a bare volume is the whole file, block for block")
{
    write_file(numbered_blocks(VOLUME_BLOCKS));
    auto image = open_image(true);
    REQUIRE(image != nullptr);
    CHECK(image->volumeInfo().kind == MacImageKind::VOLUME);
    CHECK(image->blockCount() == VOLUME_BLOCKS);
    CHECK(number_of(*image, 0) == 0);
    CHECK(number_of(*image, VOLUME_BLOCKS - 1) == VOLUME_BLOCKS - 1);
    ByteBuffer buffer;
    CHECK(image->readBlock(VOLUME_BLOCKS, buffer).is_error());
    image->close();
}

TEST_CASE("a DiskCopy 4.2 image starts after its header and ends where it says")
{
    std::vector<uint8_t> image_file = dc42_image(numbered_blocks(VOLUME_BLOCKS));
    // Tag data after the blocks isn't part of the disk.
    image_file.resize(image_file.size() + 12 * VOLUME_BLOCKS, 0xEE);
    write_file(image_file);
    auto image = open_image(true);
    REQUIRE(image != nullptr);
    CHECK(image->volumeInfo().kind == MacImageKind::DC42);
    CHECK(image->blockCount() == VOLUME_BLOCKS);
    CHECK(number_of(*image, 5) == 5);
    image->close();
}

TEST_CASE("a DiskCopy 4.2 header claiming more than the file holds is a bare volume")
{
    std::vector<uint8_t> image_file = dc42_image(numbered_blocks(VOLUME_BLOCKS));
    image_file.resize(image_file.size() - MAC_BLOCK_SIZE);
    write_file(image_file);
    auto image = open_image(true);
    REQUIRE(image != nullptr);
    CHECK(image->volumeInfo().kind == MacImageKind::VOLUME);
    image->close();
}

TEST_CASE("a drive image presents only its HFS partition")
{
    write_file(drive_image(numbered_blocks(VOLUME_BLOCKS), VOLUME_BLOCKS));
    auto image = open_image(true);
    REQUIRE(image != nullptr);
    CHECK(image->volumeInfo().kind == MacImageKind::DRIVE);
    CHECK(image->blockCount() == VOLUME_BLOCKS);
    CHECK(number_of(*image, 0) == 0);
    CHECK(number_of(*image, 7) == 7);
    image->close();
}

TEST_CASE("a partition longer than the file is cut to what the file holds")
{
    write_file(drive_image(numbered_blocks(VOLUME_BLOCKS), VOLUME_BLOCKS * 2));
    auto image = open_image(true);
    REQUIRE(image != nullptr);
    CHECK(image->blockCount() == VOLUME_BLOCKS);
    image->close();
}

TEST_CASE("a drive image with no HFS partition is refused")
{
    write_file(drive_image(numbered_blocks(VOLUME_BLOCKS), VOLUME_BLOCKS, "Apple_UNIX_SVR2"));
    CHECK(open_image(true) == nullptr);
}

TEST_CASE("an HFS volume's name and size come from its header")
{
    write_file(hfs_volume(VOLUME_BLOCKS - ALLOCATION_START - 2, SYSTEM_FOLDER_ID));
    auto image = open_image(true);
    REQUIRE(image != nullptr);
    const MacVolumeInfo &info = image->volumeInfo();
    CHECK(info.fileSystem == MacFileSystem::HFS);
    CHECK(info.name == "Fuji");
    CHECK_FALSE(info.truncated);
    CHECK(info.boot == MacBootState::BLESSED);
    image->close();
}

TEST_CASE("an HFS volume bigger than its image is reported truncated")
{
    write_file(hfs_volume(VOLUME_BLOCKS, SYSTEM_FOLDER_ID));
    auto image = open_image(true);
    REQUIRE(image != nullptr);
    CHECK(image->volumeInfo().truncated);
    image->close();
}

TEST_CASE("a read-only unblessed volume is left as it is")
{
    std::vector<uint8_t> volume = hfs_volume(VOLUME_BLOCKS - ALLOCATION_START - 2, 0);
    write_file(volume);
    auto image = open_image(true);
    REQUIRE(image != nullptr);
    CHECK(image->volumeInfo().boot == MacBootState::UNBLESSED);
    image->close();
    CHECK(read_file() == volume);
}

TEST_CASE("a writable unblessed volume gets its System Folder named in both headers")
{
    write_file(hfs_volume(VOLUME_BLOCKS - ALLOCATION_START - 2, 0));
    auto image = open_image(false);
    REQUIRE(image != nullptr);
    CHECK(image->volumeInfo().boot == MacBootState::BLESSED_NOW);
    REQUIRE(image->close().is_success());

    std::vector<uint8_t> volume = read_file();
    for (uint32_t header : {2u, VOLUME_BLOCKS - 2})
    {
        CHECK(get32(volume, header * MAC_BLOCK_SIZE + 92) == SYSTEM_FOLDER_ID);
        CHECK(get32(volume, header * MAC_BLOCK_SIZE + 96) == 2);
    }
}

TEST_CASE("a volume with no System Folder can't be blessed")
{
    std::vector<uint8_t> volume = numbered_blocks(VOLUME_BLOCKS);
    put_hfs_header(volume, VOLUME_BLOCKS - ALLOCATION_START - 2, 0);
    write_file(volume);
    auto image = open_image(false);
    REQUIRE(image != nullptr);
    CHECK(image->volumeInfo().boot == MacBootState::NO_SYSTEM);
    image->close();
}

TEST_CASE("a write lands in place and a read-only image refuses it")
{
    std::vector<uint8_t> blocks = numbered_blocks(VOLUME_BLOCKS);
    write_file(dc42_image(blocks));
    ByteBuffer written(MAC_BLOCK_SIZE, 0xA5);

    auto readOnly = open_image(true);
    REQUIRE(readOnly != nullptr);
    CHECK(readOnly->writeBlock(9, written).is_error());
    readOnly->close();

    auto image = open_image(false);
    REQUIRE(image != nullptr);
    CHECK(image->writeBlock(9, written).is_success());
    CHECK(image->writeBlock(10, written).is_success());
    REQUIRE(image->close().is_success());

    std::vector<uint8_t> after = read_file();
    std::copy(written.begin(), written.end(), blocks.begin() + 9 * MAC_BLOCK_SIZE);
    std::copy(written.begin(), written.end(), blocks.begin() + 10 * MAC_BLOCK_SIZE);
    CHECK(std::vector<uint8_t>(after.begin() + DC42_HEADER_SIZE,
                               after.begin() + DC42_HEADER_SIZE + blocks.size())
          == blocks);
    std::remove(MAC_TEST_FILE);
}
