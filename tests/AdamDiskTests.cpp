#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstring>
#include <optional>
#include <vector>

#include "disk.h"
#include "romMountStubs.h"

namespace
{

#define DDP_TEST_FILE "adam_disk_test.ddp"
#define DSK_TEST_FILE "adam_disk_test.dsk"

constexpr size_t BLOCK_SIZE = 1024;
constexpr size_t DSK_SECTOR_SIZE = 512;
constexpr uint8_t STATUS_BASE = 0x40;

// Reaches the handlers the bus calls, which are the only way in to a block
// read or write, and the mounted media to see which format took the file.
class TestDisk : public adamDisk
{
public:
    using adamDisk::adamnet_control_send;
    using adamDisk::deviceStatus;
    using adamDisk::_media;
};

// Every sector holds different bytes, so a read from the wrong place shows.
std::vector<uint8_t> numbered_sectors(size_t count, size_t sectorSize)
{
    std::vector<uint8_t> image(count * sectorSize);
    for (size_t sector = 0; sector < count; sector++)
        for (size_t offset = 0; offset < sectorSize; offset++)
            image[sector * sectorSize + offset] = static_cast<uint8_t>(sector * 3 + offset + 1);
    return image;
}

std::vector<uint8_t> slice(const std::vector<uint8_t> &image, size_t start, size_t length)
{
    return std::vector<uint8_t>(image.begin() + start, image.begin() + start + length);
}

std::vector<uint8_t> filled(size_t length, uint8_t value)
{
    return std::vector<uint8_t>(length, value);
}

void send(TestDisk &disk, ByteBuffer data)
{
    FujiAdamPacket packet(FUJI_DEVICEID::DISK, APT::MN_SEND, std::move(data));
    disk.adamnet_control_send(packet);
}

// The computer names a block in five bytes, and the drive answers with it.
std::optional<std::vector<uint8_t>> read_block(TestDisk &disk, uint32_t block)
{
    ByteBuffer request(5, 0);
    u32le_t number;
    number = block;
    memcpy(request.data(), &number, sizeof(number));

    bus.reset();
    send(disk, request);
    if (bus.outcome != Outcome::Data)
        return std::nullopt;
    return bus.answer;
}

// A write names the block first, then sends its 1024 bytes.
Outcome write_block(TestDisk &disk, uint32_t block, const std::vector<uint8_t> &data)
{
    read_block(disk, block);
    bus.reset();
    bus.incoming = data;
    send(disk, ByteBuffer(BLOCK_SIZE, 0));
    return bus.outcome;
}

// The DSK image keeps each block in two 512-byte sectors, laid out 5:1, so
// every four blocks share eight sectors.
std::vector<uint8_t> dsk_block(const std::vector<uint8_t> &image, uint32_t block)
{
    const size_t halves[4][2] = {{0, 5}, {2, 7}, {4, 1}, {6, 3}};
    size_t first_sector = block / 4 * 8;
    std::vector<uint8_t> data;
    for (size_t half : halves[block % 4])
    {
        auto sector = slice(image, (first_sector + half) * DSK_SECTOR_SIZE, DSK_SECTOR_SIZE);
        data.insert(data.end(), sector.begin(), sector.end());
    }
    return data;
}

void check_closed_once(TestDisk &disk, const MemFile &file)
{
    disk.unmount();
    CHECK(file.closes == 1);
    CHECK_FALSE(file.usedAfterClose);
}

} // namespace

TEST_CASE("a .ddp mounts as DDP and the drive reports media")
{
    MemFile file(numbered_sectors(4, BLOCK_SIZE));
    TestDisk disk;
    CHECK(disk.deviceStatus().status == (STATUS_BASE | STATUS_NO_MEDIA));

    CHECK(disk.mount(&file, DDP_TEST_FILE, file.contents().size(), DISK_ACCESS_MODE_WRITE)
          .is_success());
    CHECK(disk.device_active);
    CHECK(dynamic_cast<AdamDDP *>(disk._media.get()) != nullptr);
    CHECK(disk.deviceStatus().status == STATUS_BASE);
    check_closed_once(disk, file);
}

TEST_CASE("every DDP block reads back as stored, in any order")
{
    auto image = numbered_sectors(4, BLOCK_SIZE);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DDP_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    for (uint32_t block : {2, 0, 1, 3, 3, 1})
    {
        CAPTURE(block);
        CHECK(read_block(disk, block) == slice(image, block * BLOCK_SIZE, BLOCK_SIZE));
    }

    CHECK_FALSE(read_block(disk, 4).has_value());
    CHECK(bus.outcome == Outcome::Error);
    check_closed_once(disk, file);
}

TEST_CASE("a repeated request for a block is answered without reading the image again")
{
    auto image = numbered_sectors(4, BLOCK_SIZE);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DDP_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    CHECK(read_block(disk, 0) == slice(image, 0, BLOCK_SIZE));
    int reads = file.reads;
    CHECK(read_block(disk, 0) == slice(image, 0, BLOCK_SIZE));
    CHECK(file.reads == reads);

    disk.reset();
    CHECK(read_block(disk, 0) == slice(image, 0, BLOCK_SIZE));
    CHECK(file.reads > reads);
    check_closed_once(disk, file);
}

TEST_CASE("a block number's upper half is ignored on a disk under 64K blocks")
{
    auto image = numbered_sectors(4, BLOCK_SIZE);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DDP_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    CHECK(read_block(disk, 0x10002) == slice(image, 2 * BLOCK_SIZE, BLOCK_SIZE));
    check_closed_once(disk, file);
}

TEST_CASE("a DDP write lands in its block and reads back")
{
    auto image = numbered_sectors(4, BLOCK_SIZE);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DDP_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    std::vector<uint8_t> data = filled(BLOCK_SIZE, 0x77);
    data[700] = 0x22;
    CHECK(write_block(disk, 2, data) == Outcome::Success);

    std::vector<uint8_t> expected = image;
    std::copy(data.begin(), data.end(), expected.begin() + 2 * BLOCK_SIZE);
    CHECK(file.contents() == expected);
    CHECK(read_block(disk, 2) == data);
    check_closed_once(disk, file);
}

TEST_CASE("a DDP write past the end is refused")
{
    auto image = numbered_sectors(4, BLOCK_SIZE);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DDP_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    CHECK(write_block(disk, 4, filled(BLOCK_SIZE, 0x77)) == Outcome::Error);
    CHECK(file.contents() == image);
    check_closed_once(disk, file);
}

TEST_CASE("a disk mounted read-only refuses writes")
{
    auto image = numbered_sectors(4, BLOCK_SIZE);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DDP_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    CHECK(write_block(disk, 1, filled(BLOCK_SIZE, 0x77)) == Outcome::Error);
    CHECK(file.contents() == image);
    CHECK(read_block(disk, 1) == slice(image, BLOCK_SIZE, BLOCK_SIZE));
    check_closed_once(disk, file);
}

TEST_CASE("the config disk refuses writes")
{
    auto image = numbered_sectors(4, BLOCK_SIZE);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DDP_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());
    disk.isConfigDevice = true;

    CHECK(write_block(disk, 1, filled(BLOCK_SIZE, 0x77)) == Outcome::Error);
    CHECK(file.contents() == image);
    CHECK(read_block(disk, 1) == slice(image, BLOCK_SIZE, BLOCK_SIZE));
    check_closed_once(disk, file);
}

TEST_CASE("DSK blocks are read from their two interleaved sectors")
{
    auto image = numbered_sectors(16, DSK_SECTOR_SIZE);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    CHECK(disk.device_active);

    for (uint32_t block : {5, 0, 1, 2, 3, 7, 4, 6})
    {
        CAPTURE(block);
        CHECK(read_block(disk, block) == dsk_block(image, block));
    }

    CHECK_FALSE(read_block(disk, 8).has_value());
    CHECK(bus.outcome == Outcome::Error);
    check_closed_once(disk, file);
}

TEST_CASE("a DSK write lands in the block's two sectors and reads back")
{
    auto image = numbered_sectors(16, DSK_SECTOR_SIZE);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    // resize() after filled() trips a GCC 15 -Wstringop-overflow false positive.
    std::vector<uint8_t> data = filled(BLOCK_SIZE, 0x22);
    std::fill_n(data.begin(), DSK_SECTOR_SIZE, 0x11);
    CHECK(write_block(disk, 6, data) == Outcome::Success);

    // Block 6 is the third of the second group: sectors 12 and 9.
    std::vector<uint8_t> expected = image;
    std::fill_n(expected.begin() + 12 * DSK_SECTOR_SIZE, DSK_SECTOR_SIZE, 0x11);
    std::fill_n(expected.begin() + 9 * DSK_SECTOR_SIZE, DSK_SECTOR_SIZE, 0x22);
    CHECK(file.contents() == expected);
    CHECK(read_block(disk, 6) == data);
    check_closed_once(disk, file);
}

// The computer formats a disk by asking for block 0xFACE.
constexpr uint32_t FORMAT_BLOCK = 0xFACE;

TEST_CASE("block 0xFACE fills every block of a writable DSK with $E5")
{
    auto image = numbered_sectors(16, DSK_SECTOR_SIZE);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    // A block read before the format must not come back from a stale copy.
    CHECK(read_block(disk, 3) == dsk_block(image, 3));

    read_block(disk, FORMAT_BLOCK);
    CHECK(file.contents() == filled(image.size(), 0xE5));
    CHECK(read_block(disk, 3) == filled(BLOCK_SIZE, 0xE5));
    check_closed_once(disk, file);
}

TEST_CASE("a DSK takes writes after a format")
{
    MemFile file(numbered_sectors(16, DSK_SECTOR_SIZE));
    TestDisk disk;
    REQUIRE(disk.mount(&file, DSK_TEST_FILE, file.contents().size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    read_block(disk, FORMAT_BLOCK);
    CHECK(write_block(disk, 6, filled(BLOCK_SIZE, 0x77)) == Outcome::Success);
    CHECK(read_block(disk, 6) == filled(BLOCK_SIZE, 0x77));
    CHECK(read_block(disk, 5) == filled(BLOCK_SIZE, 0xE5));
    check_closed_once(disk, file);
}

TEST_CASE("block 0xFACE leaves a DDP alone")
{
    auto image = numbered_sectors(4, BLOCK_SIZE);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DDP_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    read_block(disk, FORMAT_BLOCK);
    CHECK(file.contents() == image);
    CHECK(read_block(disk, 2) == slice(image, 2 * BLOCK_SIZE, BLOCK_SIZE));
    check_closed_once(disk, file);
}

TEST_CASE("block 0xFACE doesn't format a disk mounted read-only")
{
    auto image = numbered_sectors(16, DSK_SECTOR_SIZE);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    read_block(disk, FORMAT_BLOCK);
    CHECK(file.contents() == image);
    CHECK(read_block(disk, 3) == dsk_block(image, 3));
    check_closed_once(disk, file);
}

TEST_CASE("unmount closes the image once and leaves the drive inactive")
{
    MemFile file(numbered_sectors(4, BLOCK_SIZE));
    TestDisk disk;
    REQUIRE(disk.mount(&file, DDP_TEST_FILE, file.contents().size(), DISK_ACCESS_MODE_READ)
            .is_success());

    check_closed_once(disk, file);
    CHECK_FALSE(disk.device_active);
    CHECK(disk._media.get() == nullptr);
    CHECK_FALSE(read_block(disk, 1).has_value());
    CHECK(file.closes == 1);
    CHECK_FALSE(file.usedAfterClose);
}

TEST_CASE("mounting over a disk closes the old image once")
{
    auto first_image = numbered_sectors(4, BLOCK_SIZE);
    auto second_image = numbered_sectors(8, BLOCK_SIZE);
    MemFile first(first_image);
    MemFile second(second_image);
    TestDisk disk;

    REQUIRE(disk.mount(&first, DDP_TEST_FILE, first_image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    REQUIRE(disk.mount(&second, DDP_TEST_FILE, second_image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    CHECK(first.closes == 1);
    CHECK(second.closes == 0);
    CHECK(read_block(disk, 6) == slice(second_image, 6 * BLOCK_SIZE, BLOCK_SIZE));
    check_closed_once(disk, second);
}

TEST_CASE("a DDP under one block doesn't mount, and the drive is left inactive")
{
    std::vector<uint8_t> image(BLOCK_SIZE - 1, 0);
    MemFile file(image);
    TestDisk disk;

    CHECK(disk.mount(&file, DDP_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ).is_error());
    CHECK_FALSE(disk.device_active);
    CHECK(disk._media.get() == nullptr);
    CHECK(file.closes == 0);
    CHECK_FALSE(file.usedAfterClose);
}

TEST_CASE("a DSK under one block doesn't mount, and the drive is left inactive")
{
    std::vector<uint8_t> image(BLOCK_SIZE - 1, 0);
    MemFile file(image);
    TestDisk disk;

    CHECK(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ).is_error());
    CHECK_FALSE(disk.device_active);
    CHECK(disk._media.get() == nullptr);
    CHECK(file.closes == 0);
    CHECK_FALSE(file.usedAfterClose);
}

TEST_CASE("an image with an unknown extension doesn't mount, and its image is left open")
{
    std::vector<uint8_t> image(BLOCK_SIZE, 0);
    MemFile file(image);
    TestDisk disk;

    CHECK(disk.mount(&file, "adam_disk_test.xyz", image.size(), DISK_ACCESS_MODE_READ).is_error());
    CHECK_FALSE(disk.device_active);
    CHECK(disk._media.get() == nullptr);
    CHECK(file.closes == 0);
    CHECK_FALSE(file.usedAfterClose);
    disk.unmount();
    CHECK(file.closes == 0);
}

TEST_CASE("a write a read-only disk refuses leaves the image alone")
{
    auto image = numbered_sectors(4, BLOCK_SIZE);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DDP_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    CHECK(write_block(disk, 1, filled(BLOCK_SIZE, 0x77)) == Outcome::Error);
    CHECK(file.contents() == image);

    CHECK(read_block(disk, 2) == slice(image, 2 * BLOCK_SIZE, BLOCK_SIZE));
    CHECK(disk.deviceStatus().status == STATUS_BASE);
    check_closed_once(disk, file);
}

TEST_CASE("a directory entry reports DDP, DSK or cartridge by name")
{
    using Entries = JoinedMediaFormats<adamDisk::Formats>;
    CHECK(Entries::entryType("game.DDP") == MEDIATYPE_DDP);
    CHECK(Entries::entryType("game.dsk") == MEDIATYPE_DSK);
    CHECK(Entries::entryType("game.rom") == MEDIATYPE_ROM);
    CHECK(Entries::entryType("game.COL") == MEDIATYPE_ROM);
    CHECK(Entries::entryType("game.bin") == MEDIATYPE_ROM);
    CHECK(Entries::entryType("notes") == MEDIATYPE_UNKNOWN);
}

TEST_CASE("a flat cartridge serves its boot blocks and padded ROM window read-only")
{
    auto image = filled(BLOCK_SIZE + 13, 0x39);
    image[0] = 0xaa;
    image[1] = 0x55;
    MemFile file(image);
    TestDisk disk;

    REQUIRE(disk.mount(&file, "adam_cart_test.col", image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());
    REQUIRE(disk._media);
    CHECK(disk._media->isReadOnly());
    CHECK(disk._media->blockCount() == 34);

    const auto stage1 = read_block(disk, 0);
    const auto stage2 = read_block(disk, 1);
    REQUIRE(stage1);
    REQUIRE(stage2);
    CHECK(stage1->at(0) == 0x3a);
    CHECK(stage2->at(0) == 0x11);
    CHECK(read_block(disk, 2) == slice(image, 0, BLOCK_SIZE));
    auto tail = slice(image, BLOCK_SIZE, 13);
    tail.resize(BLOCK_SIZE, 0);
    CHECK(read_block(disk, 3) == tail);
    CHECK(read_block(disk, 33) == filled(BLOCK_SIZE, 0));
    CHECK_FALSE(read_block(disk, 34).has_value());
    CHECK(write_block(disk, 2, filled(BLOCK_SIZE, 0x77)) == Outcome::Error);
    CHECK(file.contents() == image);
    check_closed_once(disk, file);
}

TEST_CASE("a cartridge can use the full 32 KiB ROM window")
{
    auto image = filled(32 * BLOCK_SIZE, 0x49);
    image[0] = 0x55;
    image[1] = 0xaa;
    MemFile file(image);
    TestDisk disk;

    REQUIRE(disk.mount(&file, "full.rom", image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    CHECK(read_block(disk, 33) == filled(BLOCK_SIZE, 0x49));
    CHECK_FALSE(read_block(disk, 34).has_value());
    check_closed_once(disk, file);
}

TEST_CASE("an invalid header or a banked cartridge is refused")
{
    auto banked = filled(64 * BLOCK_SIZE, 0x39);
    banked[0] = 0x55;
    banked[1] = 0xaa;
    MemFile bankedFile(banked);
    MemFile invalidFile(filled(BLOCK_SIZE, 0x39));
    TestDisk disk;

    CHECK(disk.mount(&bankedFile, "banked.rom", banked.size(), DISK_ACCESS_MODE_READ).is_error());
    CHECK(disk.mount(&invalidFile, "invalid.rom", BLOCK_SIZE, DISK_ACCESS_MODE_READ).is_error());
    CHECK_FALSE(disk.device_active);
    CHECK(bankedFile.closes == 1);
    CHECK(invalidFile.closes == 1);
}
