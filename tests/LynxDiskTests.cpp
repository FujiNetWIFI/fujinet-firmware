#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdio>
#include <optional>
#include <vector>

#include <fcntl.h>

#include "disk.h"
#include "lz4.h"
#include "romMountStubs.h"

extern int lynxErrors;

namespace
{

#define LYNX_TEST_FILE "lynx_disk_test.tmp"

constexpr size_t BLOCK_SIZE = 1024;

// Reaches the handler the bus calls, which is the only way in to a block read
// or write.
class TestDisk : public lynxDisk
{
public:
    using virtualDevice::comlynx_process;
};

// Bytes LZ4 can't shrink, so a block of them is sent raw.
std::vector<uint8_t> noise(size_t length)
{
    std::vector<uint8_t> data(length);
    uint32_t state = 1;
    for (auto &value : data)
    {
        state = state * 1103515245 + 12345;
        value = static_cast<uint8_t>(state >> 16);
    }
    return data;
}

std::vector<uint8_t> slice(const std::vector<uint8_t> &image, size_t start, size_t length)
{
    return std::vector<uint8_t>(image.begin() + start, image.begin() + start + length);
}

// The drive takes the handle over, and closes it itself.
FILE *image_file(const std::vector<uint8_t> &image)
{
    FILE *file = std::fopen(LYNX_TEST_FILE, "w+b");
    REQUIRE(file != nullptr);
    REQUIRE(std::fwrite(image.data(), 1, image.size(), file) == image.size());
    std::rewind(file);
    return file;
}

std::vector<uint8_t> file_contents()
{
    FILE *file = std::fopen(LYNX_TEST_FILE, "rb");
    REQUIRE(file != nullptr);
    std::vector<uint8_t> contents;
    for (int value = std::fgetc(file); value != EOF; value = std::fgetc(file))
        contents.push_back(static_cast<uint8_t>(value));
    std::fclose(file);
    return contents;
}

bool is_open(int descriptor) { return fcntl(descriptor, F_GETFD) != -1; }

// A packet as it comes off the wire, which is the only form whose parameters are
// read at whatever size the drive asks for.
void send(TestDisk &disk, fujiCommandID_t command, uint32_t block,
          const std::vector<uint8_t> &incoming = {})
{
    u32le_t number;
    number = block;
    ByteBuffer payload(1 + sizeof(number), static_cast<uint8_t>(command));
    memcpy(payload.data() + 1, &number, sizeof(number));

    uint8_t checksum = 0;
    for (uint8_t value : payload)
        checksum ^= value;
    u16be_t length;
    length = static_cast<uint16_t>(payload.size());

    ByteBuffer wire(1 + sizeof(length), static_cast<uint8_t>(FUJI_DEVICEID::DISK));
    memcpy(wire.data() + 1, &length, sizeof(length));
    wire.insert(wire.end(), payload.begin(), payload.end());
    wire.push_back(checksum);

    auto packet = FujiLynxPacket::fromSerialized(wire);
    REQUIRE(packet != nullptr);
    bus.reset();
    bus.incoming = incoming;
    lynxErrors = 0;
    disk.comlynx_process(*packet);
}

// The block as the Lynx sees it, after undoing whatever the drive did to send it.
std::optional<std::vector<uint8_t>> read_block(TestDisk &disk, uint32_t block)
{
    send(disk, CMD::DISK_READ, block);
    if (lynxErrors != 0 || bus.outcome != Outcome::Data || bus.answer.empty())
        return std::nullopt;

    std::vector<uint8_t> payload(bus.answer.begin() + 1, bus.answer.end());
    if (bus.answer[0] == BLOCK_RAW)
        return payload;

    std::vector<uint8_t> data(BLOCK_SIZE);
    REQUIRE(bus.answer[0] == BLOCK_LZ4);
    REQUIRE(LZ4_decompress_safe(reinterpret_cast<const char *>(payload.data()),
                                reinterpret_cast<char *>(data.data()), payload.size(),
                                data.size())
            == static_cast<int>(BLOCK_SIZE));
    return data;
}

void mount(TestDisk &disk, const std::vector<uint8_t> &image,
           disk_access_flags_t mode = DISK_ACCESS_MODE_READ,
           const char *name = "game.lnx")
{
    REQUIRE(disk.mount(image_file(image), name, image.size(), mode).is_success());
}

} // namespace

TEST_CASE("any file mounts, whatever it is called")
{
    auto image = noise(2 * BLOCK_SIZE);
    for (const char *name : {"game.lnx", "game.LYX", "notes.txt", "noextension"})
    {
        CAPTURE(name);
        TestDisk disk;
        mount(disk, image, DISK_ACCESS_MODE_READ, name);
        CHECK(disk.device_active);
        CHECK(read_block(disk, 1) == slice(image, BLOCK_SIZE, BLOCK_SIZE));
        disk.unmount();
    }
}

TEST_CASE("blocks read back as stored, in any order and when repeated")
{
    auto image = noise(4 * BLOCK_SIZE);
    TestDisk disk;
    mount(disk, image);

    for (uint32_t block : {0u, 1u, 3u, 2u, 2u, 0u, 1u})
    {
        CAPTURE(block);
        CHECK(read_block(disk, block) == slice(image, block * BLOCK_SIZE, BLOCK_SIZE));
    }
}

TEST_CASE("a block that shrinks is sent as LZ4, one that doesn't is sent raw")
{
    auto image = noise(BLOCK_SIZE);
    image.resize(2 * BLOCK_SIZE, 0x55);
    TestDisk disk;
    mount(disk, image);

    send(disk, CMD::DISK_READ, 0);
    REQUIRE(bus.answer.size() == BLOCK_SIZE + 1);
    CHECK(bus.answer[0] == BLOCK_RAW);

    send(disk, CMD::DISK_READ, 1);
    REQUIRE(bus.answer.size() <= BLOCK_COMPRESS_CUTOFF + 1);
    CHECK(bus.answer[0] == BLOCK_LZ4);
    CHECK(read_block(disk, 1) == slice(image, BLOCK_SIZE, BLOCK_SIZE));
}

TEST_CASE("a partial last block reads back padded with zeros")
{
    auto image = noise(BLOCK_SIZE + 100);
    TestDisk disk;
    mount(disk, image);

    auto expected = slice(image, BLOCK_SIZE, 100);
    expected.resize(BLOCK_SIZE, 0);
    CHECK(read_block(disk, 0) == slice(image, 0, BLOCK_SIZE));
    CHECK(read_block(disk, 1) == expected);
}

TEST_CASE("a read past the end is reported as an error")
{
    auto image = noise(BLOCK_SIZE + 100);
    TestDisk disk;
    mount(disk, image);

    for (uint32_t block : {2u, 1000u, UINT32_MAX})
    {
        CAPTURE(block);
        send(disk, CMD::DISK_READ, block);
        CHECK(lynxErrors == 1);
        CHECK(bus.answer.empty());
    }
    CHECK(read_block(disk, 0) == slice(image, 0, BLOCK_SIZE));
}

TEST_CASE("a write is refused and stores nothing")
{
    auto image = noise(2 * BLOCK_SIZE);
    for (auto mode : {DISK_ACCESS_MODE_READ, DISK_ACCESS_MODE_WRITE})
    {
        CAPTURE(mode);
        TestDisk disk;
        mount(disk, image, mode);
        CHECK(read_block(disk, 1) == slice(image, BLOCK_SIZE, BLOCK_SIZE));

        send(disk, CMD::DISK_WRITE, 1, std::vector<uint8_t>(BLOCK_SIZE, 0x77));

        CHECK(bus.outcome == Outcome::Error);
        CHECK(lynxErrors == 1);
        CHECK(bus.incoming.empty());
        CHECK(file_contents() == image);
        CHECK(read_block(disk, 1) == slice(image, BLOCK_SIZE, BLOCK_SIZE));
        disk.unmount();
    }
}

TEST_CASE("a read with nothing mounted is an error")
{
    TestDisk disk;
    send(disk, CMD::DISK_READ, 0);
    CHECK(lynxErrors == 1);
    CHECK(bus.answer.empty());
}

TEST_CASE("an empty file has no block to read")
{
    TestDisk disk;
    mount(disk, {});
    send(disk, CMD::DISK_READ, 0);
    CHECK(lynxErrors == 1);
    CHECK(bus.answer.empty());
}

TEST_CASE("a new disk is zero-filled, and one that can't be written is an error")
{
    TestDisk disk;
    lynxDisk::NewDiskRequest request = {};
    request.numBlocks = 3;

    FILE *file = image_file({});
    CHECK(disk.write_blank(file, request).is_success());
    std::fclose(file);
    CHECK(file_contents() == std::vector<uint8_t>(3 * BLOCK_SIZE, 0));

    file = std::fopen(LYNX_TEST_FILE, "rb");
    REQUIRE(file != nullptr);
    CHECK(disk.write_blank(file, request).is_error());
    std::fclose(file);
    std::remove(LYNX_TEST_FILE);
}

TEST_CASE("unmount closes the file and leaves the drive inactive")
{
    TestDisk disk;
    FILE *file = image_file(noise(BLOCK_SIZE));
    int descriptor = fileno(file);
    REQUIRE(disk.mount(file, "game.lnx", BLOCK_SIZE, DISK_ACCESS_MODE_READ).is_success());
    CHECK(is_open(descriptor));

    disk.unmount();
    CHECK_FALSE(is_open(descriptor));
    CHECK_FALSE(disk.device_active);
    CHECK_FALSE(read_block(disk, 0).has_value());
    std::remove(LYNX_TEST_FILE);
}
