// What the drive answers when an image can't supply a sector.

#include "SIODiskTestSupport.h"

namespace
{

constexpr size_t CONTROLLER_STATUS = 1;
constexpr uint8_t RECORD_NOT_FOUND = 0x10; // sent inverted

// The image's file ends after wholeSectors, though its header says it holds 720.
std::vector<uint8_t> cut_short(uint16_t wholeSectors)
{
    std::vector<uint8_t> image = atr_image(720, BOOT_SECTOR_SIZE);
    image.resize(ATR_HEADER_SIZE + wholeSectors * BOOT_SECTOR_SIZE);
    return image;
}

uint8_t controller_status(TestDisk &disk)
{
    bus.reset();
    send(disk, CMD::DISK_STATUS, 0);
    REQUIRE(bus.answer.size() == 4);
    return ~bus.answer[CONTROLLER_STATUS];
}

} // namespace

TEST_CASE("a failed ATR read sends what the drive's buffer already held")
{
    std::vector<uint8_t> image = cut_short(10);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, "short.atr", image.size(), DISK_ACCESS_MODE_READ).is_success());

    bus.reset();
    send(disk, CMD::DISK_READ, 10);
    REQUIRE(bus.outcome == Outcome::Data);
    std::vector<uint8_t> lastGood = bus.answer;

    bus.reset();
    send(disk, CMD::DISK_READ, 11);
    CHECK(bus.outcome == Outcome::DataWithError);
    CHECK(bus.answer == lastGood);
}

TEST_CASE("STATUS reports a failed ATR read until a sector reads or writes")
{
    std::vector<uint8_t> image = cut_short(10);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, "short.atr", image.size(), DISK_ACCESS_MODE_WRITE).is_success());
    CHECK(controller_status(disk) == 0);

    send(disk, CMD::DISK_READ, 11);
    CHECK(controller_status(disk) == RECORD_NOT_FOUND);
    send(disk, CMD::DISK_READ, 10);
    CHECK(controller_status(disk) == 0);

    send(disk, CMD::DISK_READ, 11);
    CHECK(controller_status(disk) == RECORD_NOT_FOUND);
    bus.reset();
    bus.incoming.assign(BOOT_SECTOR_SIZE, 0x5A);
    send(disk, CMD::DISK_WRITE, 10);
    REQUIRE(bus.outcome == Outcome::Success);
    CHECK(controller_status(disk) == 0);
}
