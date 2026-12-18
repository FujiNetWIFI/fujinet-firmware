#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdio>
#include <cstring>
#include <optional>
#include <vector>

#include "XEXMedia.h"
#include "fnSystem.h"
#include "fujiHost.h"

// What media.cpp's sibling helpers reach for; the XEX format never calls them.
void fujiHost::set_type(fujiHostType type) { _type = type; }
const char *fujiHost::get_prefix() { return ""; }
bool fujiHost::file_exists(const char *) { return false; }
fnFile *fujiHost::fnfile_open(const char *, char *, int, const char *) { return nullptr; }
file_size_t fujiHost::file_size(fnFile *) { return file_size_t(-1); }

namespace
{

// The PicoBoot image load_firmware() hands out; nullopt when the file is missing.
std::optional<std::vector<uint8_t>> testBootloader;

} // namespace

SystemManager fnSystem;
SystemManager::SystemManager() {}
int SystemManager::load_firmware(const char *, uint8_t *buffer)
{
    if (!testBootloader)
        return -1;
    if (buffer != nullptr)
        memcpy(buffer, testBootloader->data(), testBootloader->size());
    return testBootloader->size();
}

namespace
{

// fnFile is std::FILE here; a name of its own so a parallel ctest run cannot collide.
#define XEX_TEST_FILE "xexmedia_test.xex"

constexpr uint32_t PROGRAM_BYTES = 253;
constexpr uint32_t FIRST_PROGRAM_BLOCK = 0x170;
constexpr uint32_t VTOC_BLOCK = 0x167;

std::vector<uint8_t> bootloader(size_t size)
{
    std::vector<uint8_t> loader(size);
    for (size_t idx = 0; idx < size; idx++)
        loader[idx] = static_cast<uint8_t>(idx + 7);
    return loader;
}

std::vector<uint8_t> program(size_t size)
{
    std::vector<uint8_t> bytes(size);
    for (size_t idx = 0; idx < size; idx++)
        bytes[idx] = static_cast<uint8_t>(idx * 5 + 1);
    return bytes;
}

// The media owns its handle; a refused one is closed here.
std::unique_ptr<XEXMedia> open_xex(const std::vector<uint8_t> &contents)
{
    FILE *file = std::fopen(XEX_TEST_FILE, "w+b");
    REQUIRE(file != nullptr);
    REQUIRE(std::fwrite(contents.data(), 1, contents.size(), file) == contents.size());
    auto media = Media::open<XEXMedia>(XEX_TEST_FILE, file);
    if (media == nullptr)
        std::fclose(file);
    return media;
}

void remove_image()
{
    std::remove(XEX_TEST_FILE);
}

} // namespace

TEST_CASE("XEX media doesn't open without a bootloader that fits the boot sectors")
{
    testBootloader.reset();
    CHECK(open_xex(program(100)) == nullptr);

    testBootloader = bootloader(3 * 128 + 1);
    CHECK(open_xex(program(100)) == nullptr);
    remove_image();
}

TEST_CASE("the boot sectors hold the bootloader, set for 256-byte sectors")
{
    std::vector<uint8_t> loader = bootloader(300);
    loader[0] = 0x80;
    testBootloader = loader;
    auto disk = open_xex(program(100));
    REQUIRE(disk != nullptr);

    ByteBuffer buffer;
    for (uint32_t block = 0; block < 3; block++)
    {
        CAPTURE(block);
        CHECK(disk->blockSize(block) == 128);
        REQUIRE(disk->readBlock(block, buffer).is_success());
        REQUIRE(buffer.size() == 128);
        for (uint32_t idx = block == 0 ? 1 : 0; idx < 128; idx++)
        {
            size_t offset = block * 128 + idx;
            CHECK(buffer[idx] == (offset < loader.size() ? loader[offset] : 0));
        }
    }
    REQUIRE(disk->readBlock(0, buffer).is_success());
    CHECK(buffer[0] == 0x00);
    CHECK(disk->blockSize(3) == 256);
    disk.reset();
    remove_image();
}

TEST_CASE("XEX media is a disk of at least 720 sectors, with room for the whole program")
{
    testBootloader = bootloader(384);
    auto small = open_xex(program(100));
    REQUIRE(small != nullptr);
    CHECK(small->blockCount() == 720);
    CHECK(small->sideCount() == 1);
    CHECK(small->cylinderCount() == 1);
    small.reset();

    auto large = open_xex(program(PROGRAM_BYTES * 400 + 1));
    REQUIRE(large != nullptr);
    CHECK(large->blockCount() == FIRST_PROGRAM_BLOCK + 1 + 401);
    large.reset();
    remove_image();
}

TEST_CASE("the VTOC and every directory sector describe one AUTORUN file")
{
    testBootloader = bootloader(384);
    auto disk = open_xex(program(PROGRAM_BYTES * 2 + 1));
    REQUIRE(disk != nullptr);

    ByteBuffer buffer;
    REQUIRE(disk->readBlock(VTOC_BLOCK, buffer).is_success());
    REQUIRE(buffer.size() == 256);
    CHECK(buffer[0] == 2);
    CHECK(buffer[1] == 0xD0);
    CHECK(buffer[2] == 0x02);
    CHECK(buffer[3] == ((720 - 3) & 0xFF));

    for (uint32_t block = VTOC_BLOCK + 1; block < FIRST_PROGRAM_BLOCK; block++)
    {
        CAPTURE(block);
        REQUIRE(disk->readBlock(block, buffer).is_success());
        REQUIRE(buffer.size() == 256);
        CHECK(buffer[0] == 0x46);
        CHECK(buffer[1] == 3);
        CHECK(buffer[2] == 0);
        CHECK(buffer[3] == ((FIRST_PROGRAM_BLOCK + 1) & 0xFF));
        CHECK(buffer[4] == ((FIRST_PROGRAM_BLOCK + 1) >> 8));
        CHECK(memcmp(&buffer[5], "AUTORUN    ", 11) == 0);
        CHECK(buffer[16] == 0);
    }
    disk.reset();
    remove_image();
}

TEST_CASE("program sectors carry the file, each naming the next until a short one")
{
    testBootloader = bootloader(384);
    std::vector<uint8_t> bytes = program(PROGRAM_BYTES * 2 + 10);
    auto disk = open_xex(bytes);
    REQUIRE(disk != nullptr);

    ByteBuffer buffer;
    for (uint32_t idx = 0; idx < 2; idx++)
    {
        uint32_t block = FIRST_PROGRAM_BLOCK + idx;
        CAPTURE(block);
        REQUIRE(disk->readBlock(block, buffer).is_success());
        REQUIRE(buffer.size() == 256);
        CHECK(memcmp(buffer.data(), &bytes[idx * PROGRAM_BYTES], PROGRAM_BYTES) == 0);
        CHECK(buffer[253] == ((block + 2) >> 8));
        CHECK(buffer[254] == ((block + 2) & 0xFF));
        CHECK(buffer[255] == PROGRAM_BYTES);
    }

    REQUIRE(disk->readBlock(FIRST_PROGRAM_BLOCK + 2, buffer).is_success());
    CHECK(memcmp(buffer.data(), &bytes[2 * PROGRAM_BYTES], 10) == 0);
    CHECK(buffer[10] == 0);
    CHECK(buffer[253] == 0);
    CHECK(buffer[254] == 0);
    CHECK(buffer[255] == 10);

    REQUIRE(disk->readBlock(FIRST_PROGRAM_BLOCK + 3, buffer).is_success());
    CHECK(buffer[255] == 0);
    disk.reset();
    remove_image();
}

TEST_CASE("XEX media is read-only, and the sectors between the boot and the VTOC don't read")
{
    testBootloader = bootloader(384);
    auto disk = open_xex(program(100));
    REQUIRE(disk != nullptr);
    CHECK(disk->isReadOnly());

    ByteBuffer buffer;
    CHECK(disk->readBlock(3, buffer).is_error());
    CHECK(disk->readBlock(VTOC_BLOCK - 1, buffer).is_error());
    CHECK(disk->readBlock(720, buffer).is_error());
    CHECK(disk->writeBlock(FIRST_PROGRAM_BLOCK, ByteBuffer(256, 0)).is_error());
    disk.reset();
    remove_image();
}

TEST_CASE("XEX media opens only under a program's name")
{
    testBootloader = bootloader(300);
    std::vector<uint8_t> contents = program(100);
    for (const char *name : {"game.xex", "GAME.COM", "game.bin", "Game #1.xex"})
    {
        CAPTURE(name);
        FILE *file = std::fopen(XEX_TEST_FILE, "w+b");
        REQUIRE(file != nullptr);
        REQUIRE(std::fwrite(contents.data(), 1, contents.size(), file) == contents.size());
        CHECK(Media::open<XEXMedia>(name, file) != nullptr);
    }

    FILE *file = std::fopen(XEX_TEST_FILE, "w+b");
    REQUIRE(file != nullptr);
    REQUIRE(std::fwrite(contents.data(), 1, contents.size(), file) == contents.size());
    CHECK(Media::open<XEXMedia>("game.atr", file) == nullptr);
    std::fclose(file);
    remove_image();
}
